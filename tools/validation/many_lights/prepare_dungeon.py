"""Build Candle Dungeon and its reusable mesh kit. Run with Python 3.10+."""

from __future__ import annotations

import argparse
import hashlib
import json
from math import cos, sin, pi, tau, hypot
from pathlib import Path
from random import Random

from cobwebs import COBWEB_SEED, build_cobwebs
from crypt_carvings import build_carvings
from crypt_floor import build_floor, paving
from dungeon_surfaces import bake_surfaces, surface_maps
from rose_window import build_window
from votive_fittings import build_fittings, build_standards

ASSET = Path(__file__).resolve().parents[3] / "asset"
ORIGIN = (0, 0, 0)
ONE = (1, 1, 1)


def rounded(point):
    return tuple(round(x, 5) + 0.0 for x in point)


def vector(p):
    return " ".join(f"{v:g}" for v in p)


class Mesh:
    def __init__(self, name):
        self.name = name
        self.positions = {}
        self.normals = {}
        self.uvs = {}
        self.uv_shift = (0, 0)
        self.textured = False
        self.faces = []

    def face(self, *points):
        a, b, c = points[:3]
        x, y, z = (u - v for u, v in zip(b, a))
        i, j, k = (u - v for u, v in zip(c, a))
        n = (y * k - z * j, z * i - x * k, x * j - y * i)
        length = hypot(*n)
        if length < 1e-10:
            raise ValueError(f"Degenerate face in {self.name}")
        normal = rounded(v / length for v in n)
        ni = self.normals.setdefault(normal, len(self.normals) + 1)
        ids = [self.positions.setdefault(rounded(p), len(self.positions) + 1) for p in points]
        if len(set(ids)) != len(ids):
            raise ValueError(f"Collapsed vertices in {self.name}")
        # Per-face planar projections keep UV seams separate from position indices.
        axis = max(range(3), key=lambda k: abs(normal[k]))
        sign = 1 if normal[axis] > 0 else -1
        shift_u, shift_v = self.uv_shift
        corners = []
        for idx, (x, y, z) in zip(ids, points):
            u, v = ((-sign * z, y), (x, -sign * z), (sign * x, y))[axis]
            uv = rounded((u * 0.66 + shift_u, v * 0.66 + shift_v))
            corners.append((idx, self.uvs.setdefault(uv, len(self.uvs) + 1)))
        for ix in range(1, len(ids) - 1):
            self.faces.append((ni, corners[0], corners[ix], corners[ix + 1]))

    def obj(self):
        lines = [f"o {self.name}"]
        lines.extend("v " + vector(p) for p in self.positions)
        if self.textured:
            lines.extend("vt " + vector(t) for t in self.uvs)
        lines.extend("vn " + vector(n) for n in self.normals)
        for ni, *corners in self.faces:
            lines.append("f " + " ".join(f"{i}/{t if self.textured else ''}/{ni}" for i, t in corners))
        return "\n".join(lines) + "\n"

    def loft(self, rings):
        self.face(*rings[0])
        for lower, upper in zip(rings, rings[1:]):
            for i in range(len(lower)):
                self.face(lower[i - 1], upper[i - 1], upper[i], lower[i])
        self.face(*reversed(rings[-1]))

    def box(self, center, size, bevel=0):
        x, y, z = center
        a, b, c = (v / 2 for v in size)
        edges = [(a, -b, c), (a, b, c)]
        if bevel:
            edges = [
                (a - bevel, -b, c - bevel),
                (a, -b + bevel, c),
                (a, b - bevel, c),
                (a - bevel, b, c - bevel),
            ]
        self.loft(
            [
                [(x + i * w, y + h, z + j * d) for i, j in [(1, -1), (1, 1), (-1, 1), (-1, -1)]]
                for w, h, d in edges
            ]
        )

    def lathe(self, x, z, profile, sides=12):
        self.loft(
            [
                [(x + r * cos(tau * j / sides), h, z + r * sin(tau * j / sides)) for j in range(sides)]
                for h, r in profile
            ]
        )

    def vault(self, inner, outer, depth, segments, gap=0):
        for i in range(segments):
            a, b = i * pi / segments + gap, (i + 1) * pi / segments - gap
            corners = ((inner, a), (outer, a), (outer, b), (inner, b))
            front, back = [
                [(r * cos(t), r * sin(t), z) for r, t in corners] for z in (depth / 2, -depth / 2)
            ]
            self.face(*front)
            self.face(*reversed(back))
            for j in range(4):
                self.face(front[j - 1], back[j - 1], back[j], front[j])


# Linear albedo, roughness, metallic, emissive.
MATERIALS = {
    "stone": ((0.273, 0.254, 0.233), 0.76, 0, ORIGIN),
    "ruin": ((0.402, 0.362, 0.28), 0.79, 0, ORIGIN),
    "slate": ((0.165, 0.186, 0.195), 0.39, 0.035, ORIGIN),
    "wall": ((0.158, 0.174, 0.189), 0.82, 0, ORIGIN),
    "trim": ((0.373, 0.329, 0.259), 0.65, 0, ORIGIN),
    "bronze": ((0.34, 0.177, 0.062), 0.41, 0.63, ORIGIN),
    "iron": ((0.061, 0.049, 0.042), 0.34, 0.64, ORIGIN),
    "gold": ((0.76, 0.393, 0.11), 0.28, 0.67, ORIGIN),
    "velvet": ((0.30, 0.012, 0.018), 0.9, 0, ORIGIN),
    "wax": ((0.76, 0.58, 0.315), 0.51, 0, ORIGIN),
    "flame": ((1, 0.61, 0.1), 0.83, 0, (20, 5.5, 0.51)),
    "lapis": ((0.02, 0.12, 0.47), 0.65, 0, (0.035, 0.29, 1.9)),
    "ice": ((0.43, 0.82, 1), 0.65, 0, (1.1, 3.9, 6.2)),
    "amber": ((0.95, 0.25, 0.02), 0.65, 0, (4.5, 0.91, 0.058)),
    "silk": ((0.62, 0.64, 0.65), 0.68, 0, ORIGIN),
}


def material(key):
    color, roughness, metallic, emission = MATERIALS[key]
    opacity = 0.36 if key == "silk" else 1
    blended = opacity < 1
    maps = {
        param: {
            "path": f"../model/candle_dungeon/{filename}",
            "color_space": "srgb" if param == "base_color_texture" else "linear",
        }
        for param, filename in surface_maps(key).items()
    }
    if maps:
        maps["roughness_texture"]["channel"] = "r"
        maps["normal_scale"] = 0.82
    return {
        "version": 2,
        "shader": "../shader/pbr_gbuffer.shader",
        "surface": {
            "shading_model": "standard_pbr",
            "blend_mode": "alpha_blend" if blended else "opaque",
            **({"alpha_mode": "blend"} if blended else {}),
            "cull_mode": "back",
            "double_sided": False,
        },
        "parameters": {
            "base_color": [*color, opacity],
            "metallic": metallic,
            "roughness": roughness,
            "occlusion": 1,
            "emissive": [*emission, 1],
            **maps,
        },
    }


class Hall:
    def __init__(self):
        self.rng = Random(61024)
        self.meshes = {}
        self.objects = []
        self.flames = {}
        self.lights = 0

    def mesh(self, name):
        if name in self.meshes:
            raise ValueError(name)
        self.meshes[name] = Mesh(name)
        return self.meshes[name]

    def place(self, name, surface, pos, scale=ONE, yaw=0, *, casts_shadow=False):
        self.meshes[name].textured |= bool(surface_maps(surface))
        path = f"material/dungeon_{surface}.material"
        key = f"{name}_{len(self.objects)}"
        self.objects.append(
            {
                "id": key,
                "name": key,
                "kind": "static_mesh",
                "model": f"model/candle_dungeon/{name}.obj",
                "material": path,
                "materials": [path],
                "casts_shadow": casts_shadow,
                "transform": {"position": rounded(pos), "rotation_degrees": [0, yaw, 0], "scale": scale},
            }
        )

    def block(self, surface, pos, size):
        self.place("block", surface, pos, size)

    def candle_set(self, name, locations):
        wax = self.mesh(name + "_wax")
        fire = self.mesh(name + "_fire")
        detail = Random("wax-" + name)
        centers = []
        for x, z in locations:
            r = self.rng.uniform(0.038, 0.063)
            h = self.rng.uniform(0.123, 0.393)
            wax.lathe(x, z, [(0, r), (h - 0.014, r), (h, r * 0.77)], 8)
            for _ in range(2):
                angle = detail.random() * tau
                base = h * detail.uniform(0.25, 0.81)
                wax.lathe(x + r * 0.93 * cos(angle), z + r * 0.93 * sin(angle),
                          [(base, 0.004), (base + 0.011, 0.009), (h - 0.012, 0.007)], 5)
            height = self.rng.uniform(0.108, 0.177)
            lean = detail.uniform(-0.024, 0.024)
            fire.loft([
                [(x + u + radius * cos(i * tau / 7), h + y, z + radius * sin(i * tau / 7))
                 for i in range(7)]
                for u, y, radius in ((0, 0, 0.008), (0, 0.034, 0.03), (-lean * 0.22, 0.067, 0.022),
                                     (lean * 0.46, height * 0.78, 0.01), (lean, height, 0.002))
            ])
            # An opaque flame enclosing a point light would block its visibility rays.
            centers.append((x, h + height + 0.025, z))
        self.flames[name] = centers

    def candles(self, name, pos, intensity, radius):
        self.place(name + "_wax", "wax", pos)
        self.place(name + "_fire", "flame", pos)
        for local in self.flames[name]:
            p = rounded(a + b for a, b in zip(pos, local))
            key = f"candle_{self.lights:04d}"
            self.lights += 1
            t = self.rng.random()
            self.objects.append(
                {
                    "id": key,
                    "name": key,
                    "kind": "point_light",
                    "position": p,
                    "color": rounded((1, 0.31 + 0.15 * t, 0.062 + 0.065 * t)),
                    "intensity": round(intensity * (0.8 + 0.4 * self.rng.random()), 5),
                    "range": radius,
                    "enabled": True,
                    "casts_shadow": False,
                }
            )

    def prepare_kit(self):
        self.mesh("block").box(ORIGIN, ONE)
        paving(self.mesh("paving"))
        wall = self.mesh("masonry")
        for row in range(8):
            joints = [-2.0, *(-1.6 + i * 0.8 for i in range(5)), 2.0] if row % 2 else [-2 + i * 0.8 for i in range(6)]
            for start, end in zip(joints, joints[1:]):
                wall.box((0, row * 0.4 + 0.2, (start + end) / 2), (0.41, 0.395, end - start - 0.005), 0.015)
        self.mesh("roof").vault(4, 4.25, 1.98, 30, 0.0013)
        self.mesh("rib").vault(3.49, 4.06, 0.57, 24, 0.003)
        self.mesh("arch_trim").vault(3.405, 3.6, 0.69, 24, 0.0026)
        self.mesh("arch_belt").vault(3.7, 3.84, 0.605, 24, 0.001)
        pier = self.mesh("pier")
        pier.box((0, 0.145, 0), (1.12, 0.29, 1.12), 0.045)
        pier.lathe(
            0,
            0,
            [
                (0.29, 0.57),
                (0.42, 0.57),
                (0.51, 0.48),
                (0.57, 0.48),
                (0.62, 0.42),
                (2.71, 0.42),
                (2.75, 0.46),
                (2.81, 0.46),
                (2.94, 0.57),
                (3, 0.57),
            ],
            16,
        )
        pier.box((0, 3.10, 0), (1.17, 0.2, 1.17), 0.021)
        collar = self.mesh("collar")
        for y in (0.41, 0.61, 2.69, 2.87):
            r = 0.59 if y == 0.41 else 0.53 if y == 2.87 else 0.45
            collar.lathe(0, 0, [(y, r), (y + 0.043, r)], 16)
        for j in range(8):
            a = tau * j / 8
            pier.lathe(0.387 * cos(a), 0.387 * sin(a), [(0.56, 0.076), (2.76, 0.076)], 8)
        self.candle_set("row", [((self.rng.random() - 0.5) * 0.17, (i - 4.5) * 0.252) for i in range(10)])
        self.candle_set(
            "cluster",
            [
                (
                    (i % 3 - 1) * 0.175 + self.rng.uniform(-0.025, 0.025),
                    (i // 3 - 1.5) * 0.188 + self.rng.uniform(-0.02, 0.02),
                )
                for i in range(10)
            ],
        )
        self.candle_set("votive", [((i - 4.5) * 0.174, self.rng.uniform(-0.052, 0.052)) for i in range(10)])
        for name, radius, count in (("sconce", 0.61, 10), ("wheel", 1.29, 30), ("crown", 0.83, 20)):
            self.candle_set(
                name, [(radius * cos(i * tau / count), radius * sin(i * tau / count)) for i in range(count)]
            )
            ring = self.mesh(name + "_tray")
            for j in range(32):
                a, b = tau * j / 32, tau * (j + 1) / 32
                ring.loft(
                    [
                        [
                            (r * cos(t), h, r * sin(t))
                            for r, t in (
                                (radius - 0.096, a),
                                (radius + 0.096, a),
                                (radius + 0.096, b),
                                (radius - 0.096, b),
                            )
                        ]
                        for h in (-0.086, 0)
                    ]
                )
        support = self.mesh("chandelier_frame")
        for j in range(6):
            a = j * tau / 6
            x, z = cos(a), sin(a)
            for low, high, r1, r2 in ((-0.06, 0.44, 1.27, 0.84), (0.44, 1.60, 0.84, 0.018)):
                support.loft(
                    [
                        [
                            (x * r + 0.023 * cos(t * pi / 3), h, z * r + 0.023 * sin(t * pi / 3))
                            for t in range(6)
                        ]
                        for h, r in ((low, r1), (high, r2))
                    ]
                )
        support.lathe(0, 0, [(-0.48, 0.015), (-0.26, 0.125), (-0.14, 0.074), (-0.082, 0.24), (0.01, 0.24)])

    def nave(self):
        for z in (4, 0, -4, -8, -12, -16):
            self.place("paving", "slate", (0, 0, z))
            for end in (-1, 1):
                self.place("roof", "wall", (0, 3.2, z + end))
            for side in (-1, 1):
                self.place("masonry", "wall", (side * 4.20, 0, z))
                for tier in range(3):
                    top = 0.46 + 0.205 * tier
                    x = side * (2.99 + 0.355 * tier)
                    self.block("stone", (x, top / 2, z), (0.355, top, 2.63))
                    self.block("trim", (x, top - 0.04, z), (0.39, 0.08, 2.73))
                    self.candles("row", (x, top, z), 0.056, 3.4)
        for z in (2, -2, -6, -10, -14, -18):
            self.place("rib", "stone", (0, 3.2, z))
            self.place("arch_trim", "trim", (0, 3.2, z))
            self.place("arch_belt", "gold", (0, 3.2, z))
            for side in (-1, 1):
                x = side * 3.53
                self.place("pier", "stone", (x, 0, z))
                self.place("collar", "gold", (x, 0, z))
                self.place("sconce_tray", "iron", (x, 1.94, z))
                self.candles("sconce", (x, 1.94, z), 0.151, 4.35)
        for side in (-1, 1):
            for x in (1.24, 1.33):
                self.block("gold", (side * x, 0.0002, -4), (0.021, 0.002, 20))
            for i in range(10):
                pos = (side * (1.89 + 0.23 * cos(i * 2)), 0, 4.26 - i * 1.85)
                self.candles("cluster", pos, 0.052, 3.2)
        for z, y in ((-1.6, 4.36), (-10.7, 5.57)):
            for name, h in (("wheel", y), ("crown", y + 0.48)):
                self.place(name + "_tray", "gold", (0, h, z))
                # Let the candles on both tiers reach the aisle below.
                self.candles(name, (0, h, z), 0.231, 8.5)
            self.block("iron", (0, (7.25 + y) / 2, z), (0.07, 7.25 - y, 0.07))
            self.place("chandelier_frame", "iron", (0, y, z))
            for side in (-1, 1):
                self.block("iron", (side * 0.57, y - 0.07, z), (1.41, 0.086, 0.073))
                self.block("iron", (0, y - 0.07, z + side * 0.57), (0.073, 0.086, 1.41))

    def sanctuary(self):
        for i in range(4):
            self.block("stone", (0, 0.08 + i * 0.16, -16.02 - i * 0.19), (5.56, 0.16, 4.35 - i * 0.38))
        # Recess the portcullis between two banks of votive steps.
        self.block("wall", (0, 3.7, -19.20), (8, 7.4, 0.45))
        self.block("slate", (0, 0.57, -18.52), (5.6, 0.14, 1.25))
        for side in (-1, 1):
            for i in range(10):
                h = 0.74 + i * 0.11
                pos = (side * 1.99, h, -15.18 - 0.271 * i)
                self.block("stone", (pos[0], (h + 0.64) * 0.5, pos[2]), (1.85, h - 0.64, 0.271))
                self.candles("votive", pos, 0.038, 3.1)
            self.block("stone", (side * 1.11, 1.51, -18.02), (0.31, 1.76, 0.53))
            self.block("gold", (side * 1.11, 2.33, -18.02), (0.47, 0.12, 0.65))
            self.block("wall", (side * 2.6, 1.66, -18.45), (2.98, 3.3, 0.46))
            self.candles("cluster", (side * 0.79, 0.64, -17.52), 0.08, 3.8)
        self.mesh("portal").vault(0.955, 1.30, 0.56, 17, 0.005)
        self.place("portal", "trim", (0, 2.38, -18.02))
        self.block("wall", (0, 5.55, -18.57), (8.1, 4.05, 0.52))
        for i in range(-5, 6):
            h = 1.78 + (0.98 - (i * 0.18) ** 2) ** 0.5
            self.block("iron", (i * 0.18, 0.64 + h / 2, -18.78), (0.05, h, 0.06))
        for h in (1, 1.94, 2.53):
            self.block("iron", (0, h, -18.77), (2, 0.067, 0.075))
        build_window(self.mesh, lambda name, key, pos: self.place(name, key, (0, 5.23, -18.28)))

    def generate(self, web_seed=COBWEB_SEED):
        self.prepare_kit()
        self.nave()
        build_standards(self)
        self.sanctuary()
        build_fittings(self)
        build_carvings(self)
        build_floor(self)
        build_cobwebs(self, web_seed)
        self.objects.append(
            {
                "id": "moon",
                "name": "Moonlight",
                "kind": "directional_light",
                "direction": [0.24, -0.68, -0.7],
                "color": [0.106, 0.32, 1.0],
                "intensity": 0.11,
                "enabled": True,
                "casts_shadow": False,
            }
        )
        self.objects.append(
            {
                "id": "crypt_view",
                "name": "The vigil",
                "kind": "camera",
                "transform": {"position": [0, 1.68, 5.90], "rotation_degrees": [0, -90, 0], "scale": ONE},
                "projection": "perspective",
                "near_plane": 0.08,
                "far_plane": 42,
                "field_of_view_degrees": 59,
                "enabled": True,
                "priority": 0,
            }
        )
        # Keep the entire hall inside the default Aurora GI probe volume.
        for obj in self.objects:
            transform = obj.get("transform", obj)
            if "position" in transform:
                x, y, z = transform["position"]
                transform["position"] = rounded((x, y, z + 6))
        if self.lights != 1000 or len({o["id"] for o in self.objects}) != len(self.objects):
            raise ValueError("Invalid light count or duplicate object ID")
        for name, m in self.meshes.items():
            yield ASSET / f"model/candle_dungeon/{name}.obj", m.obj()
        for key in MATERIALS:
            yield ASSET / f"material/dungeon_{key}.material", json.dumps(material(key), indent=2) + "\n"
        entries = ",\n".join("    " + json.dumps(o, separators=(",", ":")) for o in self.objects)
        yield (
            ASSET / "level/candle_dungeon.level",
            '{\n  "version": 1,\n  "objects": [\n' + entries + "\n  ]\n}\n",
        )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Check generated assets without writing")
    parser.add_argument("--surfaces", action="store_true", help="Also bake or check PBR maps (NumPy and Pillow)")
    parser.add_argument("--web-seed", type=int, default=COBWEB_SEED, help="Seed for cobweb placement and strands")
    parser.add_argument("--json", action="store_true", help="Print fixture identifiers for Shader Lab comparisons")
    args = parser.parse_args()
    texels = bake_surfaces(MATERIALS, args.check) if args.surfaces else None
    maps = {filename for key in MATERIALS for filename in surface_maps(key).values()}
    for filename in sorted(maps):
        if not (ASSET / "model" / "candle_dungeon" / filename).is_file():
            raise SystemExit(f"Missing map {filename}. Rebuild with --surfaces.")
    hall = Hall()
    scene = hashlib.sha256()
    for path, data in hall.generate(args.web_seed):
        scene.update(path.relative_to(ASSET).as_posix().encode())
        scene.update(data.encode())
        if path.is_file() and path.read_text(encoding="utf-8") == data:
            continue
        if args.check:
            raise SystemExit(f"Missing or stale dungeon asset: {path}")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(data, encoding="utf-8", newline="\n")
    if args.json:
        rig = [obj for obj in hall.objects if obj["kind"] != "static_mesh"]
        print(json.dumps({
            "level": "level/candle_dungeon.level",
            "point_lights": hall.lights,
            "directional_lights": sum(obj["kind"] == "directional_light" for obj in rig),
            "meshes": len(hall.meshes),
            "web_seed": args.web_seed,
            "materials": len(MATERIALS),
            "maps": len(maps),
            "objects": len(hall.objects),
            "rig_sha256": hashlib.sha256(json.dumps(rig, sort_keys=True).encode()).hexdigest(),
            "scene_sha256": scene.hexdigest(),
            "texels_sha256": texels,
        }))
    else:
        print(f"{hall.lights} point lights, {len(hall.meshes)} meshes, {len(maps)} maps, {len(hall.objects)} objects")


if __name__ == "__main__":
    main()
