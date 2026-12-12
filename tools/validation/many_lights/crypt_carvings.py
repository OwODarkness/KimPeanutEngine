"""Instanced Romanesque stonework for the Candle Dungeon nave."""

from math import cos, pi, sin, tau
from random import Random


def _boss(mesh, peak, rim):
    for i, point in enumerate(rim):
        mesh.face(rim[i - 1], point, peak)


def _moulding(mesh, point, a, b, profile):
    for (r, z), (s, h) in zip(profile, profile[1:]):
        mesh.face(point(a, r, z), point(b, r, z), point(b, s, h), point(a, s, h))


def _sun(bronze, gold, x, y, z, size):
    def point(a, r, depth):
        return x + size * r * cos(a), y + size * r * sin(a), z + size * depth

    # A convex bronze field, raised rim and alternating long and short gilt rays.
    for j in range(24):
        a, b = j * pi / 12, (j + 1) * pi / 12
        _moulding(bronze, point, a, b, [(1, -.15), (.94, .13), (.86, .06)])
        bronze.face((x, y, z + .16 * size), point(a, .86, .06), point(b, .86, .06))
        gold.face(point(a, .31, .12), point(b, .31, .12), (x, y, z + .37 * size))
        if j % 2 == 0:
            length = .82 if j % 4 == 0 else .65
            _boss(gold, point(a, .47, .26), [
                point(a, .23, .1), point(a - .23, .43, .08),
                point(a, length, .07), point(a + .23, .43, .08),
            ])


def _pier(stone, trim, bronze, rng):
    def turn(a):
        return lambda u, y, r: (r * sin(a) + u * cos(a), y, r * cos(a) - u * sin(a))

    def leaf(mesh, p, rows):
        # Varying the widths and spine radii gives each leaf a folded, curling tip.
        last = None
        for y, width, root, ridge in rows:
            row = p(-width, y, root), p(0, y, ridge), p(width, y, root)
            if last:
                for i in (0, 1):
                    mesh.face(last[i], last[i + 1], row[i + 1])
                    mesh.face(last[i], row[i + 1], row[i])
            last = row

    stone.box((0, 3.178, 0), (1.275, .084, 1.275), .024)
    stone.box((0, 3.006, 0), (1.226, .071, 1.226), .021)
    for j in range(4):
        p = turn(j * pi / 2)
        for i in range(-3, 4):
            x = i * .157
            _boss(trim, p(x, 3.086, rng.uniform(.615, .644)), [
                p(x, 3.019, .574), p(x + .077, 3.086, .574),
                p(x, 3.153, .574), p(x - .077, 3.086, .574),
            ])

    # Ligatures below the candle trays. No relief enters the ring of flames.
    bronze.lathe(0, 0, [(1.623, .418), (1.66, .483), (1.7, .483), (1.75, .426)], 16)
    stone.lathe(0, 0, [(.648, .433), (.682, .488), (.739, .47), (.777, .409)], 16)
    for i in range(8):
        shaft = turn(tau * i / 8)
        flute = turn(tau * (i + .5) / 8)
        leaf(stone, shaft, [
            (2.527, .03, .398, .45), (2.68, .103, .4, .521),
            (2.777, .079, .437, .548), (2.88, .16, .505, .644),
            (2.934, .13, .544, .682), (2.981, .045, .549, .561),
        ])
        leaf(trim, flute, [
            (2.561, .018, .39, .412), (2.705, .077, .403, .483),
            (2.81, .041, .447, .507), (2.939, .114, .519, .63),
            (2.978, .048, .547, .563),
        ])
        leaf(bronze, shaft, [
            (1.437, .02, .397, .456), (1.639, .063, .4, .518),
            (1.747, .076, .414, .523), (1.827, .111, .4, .657),
            (1.876, .102, .399, .683),
        ])
        # Long paired lancets fit between the existing engaged shafts.
        for y, h in ((.962, .216), (1.432, .214)):
            _boss(trim, flute(0, y, .461), [
                flute(0, y - h, .415), flute(.081, y, .395),
                flute(0, y + h, .415), flute(-.081, y, .395),
            ])
        _boss(bronze, flute(0, 1.2, .485), [
            flute(0, 1.086, .414), flute(.073, 1.2, .407),
            flute(0, 1.314, .414), flute(-.073, 1.2, .407),
        ])


def _rib(stone, trim, bronze, gold, rng):
    def point(a, r, z):
        return r * cos(a), r * sin(a), z

    # The two carved bands follow the joints of the 24 existing voussoirs.
    for i in range(24):
        a, b = i * pi / 24 + .004, (i + 1) * pi / 24 - .004
        mid = (a + b) / 2
        r = rng.uniform(3.335, 3.359)
        profile = [
            (3.565, .32), (3.54, .396), (3.436, .393), (r, .29),
            (r, -.286), (3.446, -.323),
        ]
        if 10 <= i <= 13:
            # The second chandelier reaches the vault. Keep the crown on the front face.
            profile[-2:] = [(r, .245), (3.446, .211)]
        else:
            # Dogtooth pyramids on the intrados catch light from below.
            _boss(trim, point(mid, r - rng.uniform(.067, .119), 0), [
                point(a, r + .009, 0), point(mid, r + .009, .254),
                point(b, r + .009, 0), point(mid, r + .009, -.254),
            ])
        _moulding(stone, point, a, b, profile)
        stone.face(*(point(a, *p) for p in profile))
        stone.face(*(point(b, *p) for p in reversed(profile)))
        if i in (11, 12):
            continue
        if i in (2, 21):
            _sun(bronze, gold, *point(mid, 3.776, .305), .19)
            continue
        for j in range(3):
            t = a + (b - a) * (j + .5) / 3
            _boss(bronze, point(t, 3.767, rng.uniform(.343, .38)), [
                point(t, 3.673, .276), point(t - .021, 3.767, .293),
                point(t, 3.87, .276), point(t + .021, 3.767, .293),
            ])


def _keystone(trim, bronze, gold):
    trim.loft([
        [(x, y, z) for x, z in ((w, .249), (w, d), (-w, d), (-w, .249))]
        for y, w, d in ((3.122, .135, .393), (3.205, .225, .49), (3.945, .399, .49), (4.008, .428, .388))
    ])
    _sun(bronze, gold, 0, 3.582, .492, .292)


def _arcade(stone, slate, bronze, trim):
    # Recessed blind arches, clear of the top row of votives and the wall piers.
    stone.box((0, 3.115, .03), (2.71, .137, .192), .029)
    stone.box((0, 1.363, .012), (2.688, .087, .149), .018)
    for x in (-1.248, -.416, .416, 1.248):
        stone.lathe(x, .03, [
            (1.394, .087), (1.475, .089), (1.548, .055), (2.463, .055),
            (2.517, .095), (2.577, .095),
        ], 8)
    for x in (-.832, 0, .832):
        def point(a, r, z):
            return x + r * cos(a), 2.56 + r * sin(a), z

        slate.box((x, 1.9825, -.006), (.69, 1.155, .066))
        for i in range(12):
            a, b = i * pi / 12, (i + 1) * pi / 12
            slate.face((x, 2.56, .027), point(a, .345, .027), point(b, .345, .027))
            _moulding(stone, point, a, b, [(.415, -.023), (.389, .098), (.329, .122), (.291, .018)])
        _sun(bronze, trim, x, 2.495, .028, .216)
        _boss(bronze, (x, 1.989, .107), [
            (x, 1.51, .017), (x + .142, 2.08, .021), (x, 2.323, .021), (x - .142, 2.08, .021),
        ])


def build_carvings(hall):
    rng = Random(4301)
    ribs = (2, -2, -6, -10, -14, -18)

    def kit(name, surfaces, locations):
        for surface in surfaces:
            key = f"crypt_{name}_{surface}"
            part = hall.mesh(key)
            for pos, yaw in locations:
                hall.place(key, surface, pos, yaw=yaw)
            yield part

    piers = [((x, 0, z), 0) for x in (-3.53, 3.53) for z in ribs]
    arches = [((0, 3.2, z), 0) for z in ribs]
    walls = [((s * 3.995, 0, z + 2), -90 * s) for s in (-1, 1) for z in ribs]
    _pier(*kit("pier", ("ruin", "trim", "bronze"), piers), rng)
    _rib(*kit("rib", ("ruin", "trim", "bronze", "gold"), arches), rng)
    # Leave the last crown clear of the sanctuary rose.
    _keystone(*kit("keystone", ("trim", "bronze", "gold"), arches[:-1]))
    _arcade(*kit("arcade", ("ruin", "slate", "bronze", "trim"), walls))
