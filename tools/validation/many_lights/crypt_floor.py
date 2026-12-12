"""Carved processional floor and debris, authored in the hall's local coordinates."""

from math import cos, sin, tau
from random import Random


def paving(floor):
    rng = Random(48761)
    for row in range(5):
        divisions = [-4] + [i + rng.uniform(-0.28, 0.28) for i in range(-3, 4)] + [4]
        for x0, x1 in zip(divisions, divisions[1:]):
            x, z = (x1 + x0) / 2, (row - 2) * 0.8
            a, b = (x1 - x0) / 2 - 0.004, 0.395
            cuts = [rng.uniform(0.013, 0.082) for _ in range(4)]
            bevel = rng.uniform(0.009, 0.024)
            floor.uv_shift = (rng.random(), rng.random())

            def rim(inset, y):
                ring = []
                for i, (u, v) in enumerate(((1, -1), (1, 1), (-1, 1), (-1, -1))):
                    for j in range(2):
                        da, db = (cuts[i], 0) if (i + j) % 2 == 0 else (0, cuts[i])
                        ring.append((x + u * (a - da - inset), y, z + v * (b - db - inset)))
                return ring

            floor.loft([rim(0, -0.1), rim(0, -bevel), rim(bevel, rng.uniform(-0.007, -0.001))])


def build_floor(hall):
    rng = Random(18261)
    ashlar = hall.mesh("processional_stone")
    fillet = hall.mesh("processional_brass")
    ground = hall.mesh("processional_ground")

    def point(r, t, h):
        return r * cos(t), h, -r * sin(t)

    def ring(mesh, inside, outside, h, count=96, gap=0):
        for i in range(count):
            a, b = tau * i / count + gap, tau * (i + 1) / count - gap
            mesh.face(point(inside, a, h), point(outside, a, h),
                      point(outside, b, h), point(inside, b, h))

    # The inlaid twelve-petal wheel echoes the lancets in the apse.
    ground.lathe(0, 0, [(-0.035, 1.17), (0.002, 1.166)], 96)
    for a, b in ((0.154, 0.179), (0.783, 0.805), (0.88, 0.9), (1.06, 1.08), (1.14, 1.16)):
        ring(fillet, a, b, 0.005)
    for a, b, count in ((0.81, 0.872, 72), (1.086, 1.134, 96)):
        ring(ashlar, a, b, 0.004, count, 0.004)
    for i in range(12):
        t = tau * i / 12
        for j, (start, end, width, mesh) in enumerate(((0.19, 0.775, 0.224, ashlar), (0.38, 0.76, 0.09, fillet))):
            angle = t + j * tau / 24
            mesh.face(point(start, angle, 0.004), point(0.54, angle - width, 0.004),
                      point(end, angle, 0.004), point(0.54, angle + width, 0.004))
        fillet.face(point(0.34, t, 0.006), point(0.5, t - 0.063, 0.006),
                    point(0.69, t, 0.006), point(0.5, t + 0.063, 0.006))
    for i in range(48):
        t = tau * i / 48
        mesh = fillet if i % 4 == 0 else ashlar
        mesh.face(point(0.908, t, 0.004), point(0.988, t - 0.058, 0.004),
                  point(1.054, t, 0.004), point(0.988, t + 0.058, 0.004))
    for z in (1.45, -5.75, -12.95):
        for mesh, material in ((ashlar, "trim"), (fillet, "gold"), (ground, "iron")):
            hall.place(mesh.name, material, (0, 0, z))

    for material in ("stone", "ruin", "wall"):
        rubble = hall.mesh("spalls_" + material)
        for _ in range(170):
            x = rng.choice((-1, 1)) * rng.uniform(1.38, 2.79)
            z = rng.uniform(-13.82, 5.87)
            r = 0.009 + 0.093 * rng.random() ** 3
            h = r * rng.uniform(0.34, 0.74)
            n = rng.randrange(4, 7)
            outline = [(r * cos(tau * i / n), r * sin(tau * i / n) * rng.uniform(0.49, 0.96)) for i in range(n)]
            rubble.loft([[(x + s * u, y, z + s * v) for u, v in outline]
                         for s, y in ((1, -0.016), (0.67, h * 0.7), (0.34, h))])
        hall.place(rubble.name, material, (0, 0, 0))
