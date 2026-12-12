"""Replace Candle Dungeon's static flame meshes in a separate particle level."""

from __future__ import annotations

import argparse
import json
from math import cos, dist, sin, tau
from pathlib import Path
from random import Random
from statistics import fmean

from prepare_dungeon import ASSET, Hall, Mesh, ONE, ORIGIN, rounded

SOURCE = ASSET / "level/candle_dungeon.level"
OUTPUT = ASSET / "level/candle_dungeon_particles.level"
LIFETIME = 0.25
IRON = "material/dungeon_iron.material"


class FlameProfiles:
    def __init__(self):
        self.wicks = []

    def loft(self, rings):
        # The first ring sits on the wax. The tip can lean away from the wick.
        base = tuple(fmean(axis) for axis in zip(*rings[0], strict=True))
        height = rings[-1][0][1] - base[1]
        if height <= 0:
            raise ValueError("Invalid flame height")
        self.wicks.append((base, height))


class WickKit(Hall):
    def mesh(self, name):
        if name.endswith("_fire"):
            self.meshes[name] = FlameProfiles()
            return self.meshes[name]
        return super().mesh(name)


def wick_mesh(name, profiles):
    mesh = Mesh(name)
    mesh.textured = True
    rng = Random(name)
    for (x, y, z), _ in profiles.wicks:
        angle = rng.uniform(0, tau)
        dx, dz = cos(angle), sin(angle)
        mesh.loft([
            [(x + bend * dx + radius * cos(tau * i / 6), y + h,
              z + bend * dz + radius * sin(tau * i / 6)) for i in range(6)]
            for h, bend, radius in ((-0.003, 0, 0.0028), (0.011, 0.0006, 0.0028),
                                    (0.022, 0.004, 0.0024))
        ])
    return mesh.obj()


def emitter(light, position, height):
    seed = int(light["id"].removeprefix("candle_")) + 1
    rng = Random(seed)
    # Draft direction and wick size are stable across level regeneration.
    draft = rng.uniform(0.0, tau)
    lean = rng.uniform(0.01, 0.10)
    lift = height * rng.uniform(0.60, 1.03)
    radius = rng.uniform(0.033, 0.055)
    heat = rng.random()
    energy = rng.uniform(0.64, 1.28)
    return {
        "id": light["id"] + "_flame",
        "kind": "particle_emitter",
        "transform": {"position": position, "rotation_degrees": ORIGIN, "scale": ONE},
        "seed": seed,
        "capacity": 32,
        "rate_per_second": 120,
        "burst": 0,
        "lifetime_seconds": LIFETIME,
        "velocity": rounded((lean * cos(draft), lift / LIFETIME, lean * sin(draft))),
        "velocity_spread": [0.002, 0.005, 0.002],
        "gravity": ORIGIN,
        "half_size": round(radius, 5),
        "linear_rgb": rounded((energy, energy * (0.46 + 0.68 * heat), energy * (0.16 + heat))),
        "candle_flame": True,
    }


def generate():
    scene = json.loads(SOURCE.read_text(encoding="utf-8"))
    if scene.keys() != {"version", "objects"} or scene["version"] != 1:
        raise ValueError(f"Unexpected level schema in {SOURCE}")
    kit = WickKit()
    kit.prepare_kit()
    objects = scene["objects"]
    result = []
    outputs = {}
    seeds = set()
    for index, obj in enumerate(objects):
        if obj["kind"] != "static_mesh" or not obj["model"].endswith("_fire.obj"):
            result.append(obj)
            continue
        transform = obj["transform"]
        if tuple(transform["rotation_degrees"]) != ORIGIN or tuple(transform["scale"]) != ONE:
            raise ValueError(f"Expected translation-only flame placement at {obj['id']}")
        group = Path(obj["model"]).stem
        profiles = kit.meshes[group]
        name = group.removesuffix("_fire") + "_wicks"
        path = f"model/particles/{name}.obj"
        if ASSET / path not in outputs:
            outputs[ASSET / path] = wick_mesh(name, profiles)
        key = obj["id"].replace(group, name, 1)
        result.append({**obj, "id": key, "name": key, "model": path, "material": IRON, "materials": [IRON]})
        # Hall.candles places the matching lights immediately after each fire mesh.
        for offset, (base, height) in enumerate(profiles.wicks, 1):
            if index + offset >= len(objects):
                raise ValueError(f"Missing candle lights after {obj['id']}")
            light = objects[index + offset]
            x, y, z = rounded(a + b for a, b in zip(transform["position"], base, strict=True))
            expected_light = (x, y + height + 0.025, z)
            if light["kind"] != "point_light" or dist(light["position"], expected_light) > 0.00003:
                raise ValueError(f"Light and wick disagree at {obj['id']} candle {offset}")
            flame = emitter(light, rounded((x, y + 0.01, z)), height)
            seeds.add(flame["seed"])
            result.append(flame)

    if sum(o["kind"] == "point_light" for o in result) != 1000:
        raise ValueError("Expected 1,000 original candle lights")
    if sum(o["kind"] == "particle_emitter" for o in result) != 1000 or seeds != set(range(1, 1001)):
        raise ValueError("Expected 1,000 candle emitters with distinct seeds")
    if len({o["id"] for o in result}) != len(result):
        raise ValueError("Duplicate object ID")
    if any(o.get("material") == "material/dungeon_flame.material" for o in result):
        raise ValueError("Static flame remains in the particle level")
    entries = ",\n".join("    " + json.dumps(o, separators=(",", ":"), allow_nan=False) for o in result)
    outputs[OUTPUT] = '{\n  "version": 1,\n  "objects": [\n' + entries + "\n  ]\n}\n"
    return outputs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Verify the particle level and wick meshes without writing")
    args = parser.parse_args()
    outputs = generate()
    for path, data in outputs.items():
        if path.is_file() and path.read_text(encoding="utf-8") == data:
            continue
        if args.check:
            raise SystemExit(f"Missing or stale particle asset: {path}")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(data, encoding="utf-8", newline="\n")
    print(f"{OUTPUT.name}: 1,000 candle emitters, 1,000 original point lights, {len(outputs) - 1} wick meshes")


if __name__ == "__main__":
    main()
