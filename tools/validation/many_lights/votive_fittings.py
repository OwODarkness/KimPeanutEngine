"""Chased metalwork and embroidered processional standards for Candle Dungeon."""

from math import cos, sin, tau
from random import Random


def build_fittings(hall):
    bronze = hall.mesh("chandelier_bronze")
    gilt = hall.mesh("chandelier_gilt")
    iron = hall.mesh("chandelier_forge")

    def polar(a, r, y):
        return r * cos(a), y, r * sin(a)

    def molding(a, b, left, right, finishes):
        for i, mesh in enumerate(finishes):
            mesh.face(
                polar(a, *left[i]), polar(a, *left[i + 1]),
                polar(b, *right[i + 1]), polar(b, *right[i]),
            )

    def boss(mesh, a, r, y, width, height, relief):
        rim = [
            polar(a, r, y - height), polar(a - width / r, r, y),
            polar(a, r, y + height), polar(a + width / r, r, y),
        ]
        for j in range(4):
            mesh.face(rim[j - 1], rim[j], polar(a, r + relief, y))
            bronze.face(rim[j], rim[j - 1], polar(a, r - relief * 0.58, y))

    # Lipped channels follow the original 32-sided trays. Keep the wax seats open.
    for name, r, y in (("wheel", 1.29, 0), ("crown", 0.83, 0.48)):
        section = [
            (r - 0.103, y), (r - 0.103, y - 0.074), (r - 0.074, y - 0.109),
            (r + 0.087, y - 0.109), (r + 0.119, y - 0.089), (r + 0.105, y - 0.073),
            (r + 0.105, y - 0.028), (r + 0.121, y - 0.014), (r + 0.095, y + 0.008),
            (r + 0.086, y - 0.006),
        ]
        for i in range(32):
            molding(i * tau / 32, (i + 1) * tau / 32, section, section,
                    (bronze, gilt, bronze, gilt, bronze, iron, bronze, gilt, bronze))
            boss(gilt, (i + 0.5) * tau / 32, r + 0.098, y - 0.051, 0.053, 0.034, 0.035)
        for x, _, z in hall.flames[name]:
            bronze.lathe(x, z, [(y - 0.006, 0.072), (y + 0.018, 0.087), (y + 0.049, 0.067)], 7)
        for i in range(10):
            # Trefoil crests between candle sockets.
            a = i * tau / 10 + tau / (2 * len(hall.flames[name]))
            boss(bronze, a, r + 0.104, y + 0.056, 0.054, 0.105, 0.039)
            for sign in (-1, 1):
                boss(gilt, a + sign * 0.047 / r, r + 0.104, y + 0.032, 0.028, 0.061, 0.031)

    # A pointed arcade under the wheel, with a dark arris and a bright lower bevel.
    def bead(y):
        return [(1.32, y), (1.345, y - 0.024), (1.37, y), (1.345, y + 0.023), (1.32, y)]

    for i in range(12):
        a = i * tau / 12
        heights = (-0.282, -0.259, -0.235, -0.194, -0.109, -0.194, -0.235, -0.259, -0.282)
        for j, (lo, hi) in enumerate(zip(heights, heights[1:])):
            molding(a + j * tau / 96, a + (j + 1) * tau / 96,
                    bead(lo), bead(hi), (bronze, gilt, bronze, iron))
        x, _, z = polar(a, 1.345, 0)
        iron.lathe(x, z, [(-0.298, 0.024), (-0.164, 0.024), (-0.096, 0.054)], 6)
        gilt.lathe(x, z, [(-0.327, 0.042), (-0.289, 0.067), (-0.252, 0.039)], 6)
        tip = -0.418 if i % 2 else -0.516
        bronze.lathe(x, z, [(tip, 0.006), (-0.354, 0.057), (-0.319, 0.038)], 6)
        boss(gilt, a, 1.345, -0.186, 0.048, 0.079, 0.053)

        # Forged mandorlas connect the hub to the rim, below the old cross braces.
        for sign in (-1, 1):
            rings = []
            for r, angle, y in ((0.207, 0, -0.106), (0.432, 0.104, -0.153),
                                (0.716, 0.164, -0.177), (0.993, 0.123, -0.151), (1.246, 0, -0.109)):
                rings.append([
                    polar(a + sign * angle + dx / r, r, y + dy)
                    for dx, dy in ((-0.019, -0.015), (0.019, -0.015), (0.019, 0.015), (-0.019, 0.015))
                ])
            bronze.loft(rings)
        # Gilt lancets catch light from the nave floor.
        leaf = [polar(a, 0.181, -0.118), polar(a - 0.109, 0.513, -0.17),
                polar(a, 0.91, -0.173), polar(a + 0.109, 0.513, -0.17)]
        for j in range(4):
            gilt.face(leaf[j - 1], leaf[j], polar(a, 0.52, -0.224))
            bronze.face(leaf[j], leaf[j - 1], polar(a, 0.52, -0.132))

    bronze.lathe(0, 0, [(-0.484, 0.018), (-0.286, 0.149), (-0.22, 0.116),
                        (-0.177, 0.13), (-0.094, 0.268), (-0.057, 0.254)], 12)
    gilt.lathe(0, 0, [(-0.565, 0.007), (-0.461, 0.053), (-0.421, 0.039)], 8)
    for y, r in ((-0.287, 0.151), (-0.113, 0.252), (0.116, 0.1), (0.503, 0.115), (1.516, 0.153)):
        gilt.lathe(0, 0, [(y - 0.027, r * 0.83), (y, r + 0.013), (y + 0.027, r * 0.91)], 12)
    bronze.lathe(0, 0, [(0, 0.165), (0.096, 0.098), (0.213, 0.067), (0.345, 0.152),
                        (0.404, 0.135), (0.473, 0.082), (0.525, 0.088), (0.646, 0.045)], 12)
    bronze.lathe(0, 0, [(1.43, 0.054), (1.509, 0.147), (1.586, 0.137), (1.625, 0.065)], 12)

    anchors = [obj["transform"]["position"] for obj in hall.objects
               if obj.get("model") == "model/candle_dungeon/chandelier_frame.obj"]
    for pos in anchors:
        for mesh, finish in ((bronze, "bronze"), (gilt, "gold"), (iron, "iron")):
            hall.place(mesh.name, finish, pos)


def build_standards(hall):
    cloth = hall.mesh("banner")
    gold = hall.mesh("crest")
    wear = Random(1843)
    columns = [i / 40 for i in range(-20, 21)]

    def fold(x):
        return 0.046 * cos(16 * x + 0.4) + 0.019 * sin(27 * x - 0.47) + 0.009 * cos(42 * x)

    def point(x, y, depth):
        return x + 0.025 * (1.76 - y), y, depth + 0.039 * (1.76 - y)

    # Clip the appliqué to the fabric's individual pleats to keep the threads on the cloth.
    def clip(vertices, edge, sign):
        result = []
        for i, (x, y) in enumerate(vertices):
            u, v = vertices[i - 1]
            if (u - edge) * (x - edge) < 0:
                result.append((edge, v + (y - v) * (edge - u) / (x - u)))
            if (x - edge) * sign >= 0:
                result.append((x, y))
        return result

    def stitch(*vertices):
        vertices = [(round(x, 6), round(y, 6)) for x, y in vertices]
        left = min(p[0] for p in vertices)
        right = max(p[0] for p in vertices)
        for a, b in zip(columns, columns[1:]):
            if right <= a or left >= b:
                continue
            cut = clip(clip(vertices, a, 1), b, -1)
            for side in (1, -1):
                points = [point(x, y, fold(a) + (fold(b) - fold(a)) * (x - a) / (b - a) + 0.005 * side)
                          for x, y in cut]
                gold.face(*points[::side])

    # Ragged cuts below the two woven chevrons leave a few dangling strips.
    hem = [0.74 * abs(x) + wear.uniform(-0.025, 0.035) for x in columns]
    for i in (2, 8, 11, 17, 25, 32, 38):
        hem[i] = abs(columns[i]) * 0.74 + wear.uniform(0.076, 0.142)
    edge = [point(x, y, fold(x) + wear.uniform(-0.034, 0.034)) for x, y in zip(columns, hem)]
    for i, (a, b) in enumerate(zip(columns, columns[1:])):
        pa, pb = point(a, 1.751, fold(a)), point(b, 1.751, fold(b))
        ra, rb = point(a, 0.74 * abs(a) + 0.154, fold(a)), point(b, 0.74 * abs(b) + 0.154, fold(b))
        for panel in ((ra, rb, pb, pa), (edge[i], edge[i + 1], rb), (edge[i], rb, ra)):
            cloth.face(*panel)
            cloth.face(*reversed(panel))

    for sign in (-1, 1):
        for y, thickness in ((0.164, 0.012), (0.195, 0.031)):
            x = 0.445 * sign
            h = y + abs(x) * 0.74
            stitch(*[(0, y), (x, h), (x, h + thickness), (0, y + thickness)][::sign])
        for offset, width in ((0.417, 0.026), (0.465, 0.009)):
            x = sign * offset
            stitch((x - width / 2, 0.546), (x + width / 2, 0.546),
                   (x + width / 2, 1.607), (x - width / 2, 1.607))

    for y in (1.608, 1.715):
        stitch((-0.495, y), (0.495, y), (0.495, y + 0.014), (-0.495, y + 0.014))
    for i in range(-4, 5):
        x = i * 0.108
        stitch((x - 0.036, 1.666), (x, 1.635), (x + 0.036, 1.666), (x, 1.697))

    # Twelve lancets echo the sanctuary rose. Lengthen the two vertical rays.
    def rose(radius, petal):
        return radius * cos(tau * petal / 12), 1.058 + radius * sin(tau * petal / 12)

    for i in range(12):
        tip = 0.492 if i == 3 else 0.67 if i == 9 else 0.361 if i % 2 == 0 else 0.301
        stitch(rose(0.211, i), rose(0.262, i - 0.265), rose(tip, i), rose(0.262, i + 0.265))
        stitch(rose(0.18, i), rose(0.203, i), rose(0.203, i + 1), rose(0.18, i + 1))
        stitch(rose(0.054, i), rose(0.109, i - 0.319), rose(0.17, i), rose(0.109, i + 0.319))
    stitch(*(rose(0.045, i) for i in range(12)))

    for x in (-0.45, -0.225, 0, 0.225, 0.45):
        cloth.box((x, 1.793, fold(x) * 0.5), (0.067, 0.148, 0.081), 0.009)
        gold.box((x, 1.843, 0), (0.078, 0.068, 0.104), 0.012)
    for x in (-0.706, 0.706):
        gold.lathe(x, 0, [(1.72, 0.005), (1.839, 0.073), (1.88, 0.047), (1.982, 0.005)], 6)

    for z in (-1.52, -9.52):
        for side in (-1, 1):
            pos = (side * 2.53, 2.52, z)
            hall.block("iron", (side * 2.7, 4.36, z), (1.83, 0.047, 0.045))
            hall.place("banner", "velvet", pos)
            hall.place("crest", "gold", pos)
