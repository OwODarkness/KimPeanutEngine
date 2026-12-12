"""Generate just the small candle's three original meshes using the dungeon mesh writer."""

import argparse
from math import cos, sin, tau

from prepare_dungeon import ASSET, Mesh


def meshes():
    dish = Mesh("brass_dish")
    dish.textured = True
    dish.lathe(0, 0, [(0.0, 0.117), (0.004, 0.126), (0.011, 0.126),
                       (0.016, 0.112), (0.024, 0.159), (0.046, 0.187),
                       (0.051, 0.187), (0.054, 0.184), (0.054, 0.180),
                       (0.049, 0.178), (0.032, 0.155), (0.025, 0.119)], 64)
    dish.lathe(0, 0, [(0.024, 0.096), (0.030, 0.105), (0.038, 0.098)], 64)
    yield dish

    wax = Mesh("beeswax")
    rings = []
    for height, radius, melt in [(0.037, 0.084, 0), (0.041, 0.087, 0),
                                 (0.293, 0.087, 0.5), (0.308, 0.088, 1),
                                 (0.313, 0.083, 1), (0.311, 0.075, 1),
                                 (0.3, 0.058, 0.3), (0.296, 0.034, 0)]:
        ring = []
        for i in range(64):
            a = i * tau / 64
            y = height + melt * (0.007 * cos(3 * a) + 0.004 * sin(7 * a) + 0.002 * cos(11 * a))
            ring.append((radius * cos(a), y, radius * sin(a)))
        rings.append(ring)
    wax.loft(rings)
    for a, length, r in [(0.46, 0.087, 0.011), (0.69, 0.051, 0.008), (1.4, 0.039, 0.009),
                         (1.83, 0.146, 0.009), (1.96, 0.111, 0.007), (2.67, 0.062, 0.011),
                         (3.5, 0.097, 0.009), (4.98, 0.1, 0.012), (5.64, 0.072, 0.01)]:
        base = 0.3 - length
        wax.lathe(0.083 * cos(a), 0.083 * sin(a),
                  [(base, 0.002), (base + r, r), (base + 2*r, r * 0.8),
                   (0.286, r), (0.297, r * 1.22), (0.304, 0.004)], 10)
    yield wax

    wick = Mesh("wick")
    wick.textured = True
    wick.loft([[(x + 0.003 * cos(i * tau / 8), y, 0.003 * sin(i * tau / 8)) for i in range(8)]
               for x, y in [(0, 0.294), (0.0005, 0.311), (-0.002, 0.322), (-0.005, 0.326)]])
    yield wick


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    for mesh in meshes():
        path = ASSET / "model/particles" / (mesh.name + ".obj")
        if args.check:
            if path.read_text(encoding="utf-8") != mesh.obj():
                raise SystemExit(f"Stale mesh {mesh.name}")
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(mesh.obj(), encoding="utf-8", newline="\n")
