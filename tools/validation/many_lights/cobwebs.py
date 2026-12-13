"""Seeded orb webs for the sheltered corners beside the nave piers."""

from math import cos, hypot, pi, sin, tau
from random import Random


COBWEB_SEED = 80421


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _unit(v):
    length = hypot(*v)
    return tuple(value / length for value in v)


def _delta(a, b):
    return tuple(x - y for x, y in zip(a, b))


def _lerp(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


def _strand(mesh, points, plane_normal, radius):
    rings = []
    for i, point in enumerate(points):
        tangent = _unit(_delta(points[min(i + 1, len(points) - 1)], points[max(0, i - 1)]))
        u = _unit(_cross(tangent, plane_normal))
        v = _cross(u, tangent)
        rings.append([
            tuple(p + radius * (a * cos(angle) + b * sin(angle)) for p, a, b in zip(point, u, v))
            for angle in (tau * j / 5 for j in range(5))
        ])
    mesh.loft(rings)


def _weave(mesh, corners, rng):
    upper_pier, upper_wall, lower_wall, lower_pier = corners
    plane_normal = _unit(_cross(_delta(upper_wall, upper_pier), _delta(lower_pier, upper_pier)))
    slack = rng.uniform(0.07, 0.16)
    bow = rng.uniform(-0.09, 0.09)

    def point(uv):
        u, v = uv
        x, y, z = _lerp(_lerp(upper_pier, upper_wall, u), _lerp(lower_pier, lower_wall, u), v)
        span = sin(pi * u)
        return x, y - slack * span * (1.0 - 0.35 * v), z + bow * span * sin(pi * v)

    hub = rng.uniform(0.35, 0.56), rng.uniform(0.35, 0.56)
    spokes = rng.randrange(11, 16)
    phase = rng.uniform(0.03, 0.22)
    tips = []
    for spoke in range(spokes):
        angle = phase + tau * (spoke + rng.uniform(-0.27, 0.27)) / spokes
        direction = cos(angle), sin(angle)
        distances = [(float(d > 0.0) - h) / d for h, d in zip(hub, direction) if abs(d) > 1e-8]
        tip = tuple(h + min(distances) * d for h, d in zip(hub, direction))
        tips.append(tip)

    turns = rng.randrange(5, 8)
    count = turns * spokes
    winding = [
        _lerp(hub, tips[i % spokes], 0.14 + 0.72 * i / count + rng.uniform(-0.016, 0.016))
        for i in range(count + 1)
    ]
    for j, tip in enumerate(tips):
        path = [hub, *winding[j::spokes], tip]
        _strand(mesh, [point(p) for p in path], plane_normal, rng.uniform(0.0024, 0.0032))

    damaged_sector = rng.randrange(spokes)
    for i, (a, b) in enumerate(zip(winding, winding[1:])):
        if i > spokes and ((i % spokes == damaged_sector and i >= 3 * spokes) or rng.random() < 0.065):
            continue
        middle = _lerp(_lerp(a, b, 0.5), hub, rng.uniform(0.01, 0.085))
        _strand(mesh, [point(p) for p in (a, middle, b)], plane_normal, rng.uniform(0.0017, 0.0025))

    # The frame catches the spoke tips and carries them out to the four stone anchors.
    for axis in (0, 1):
        for edge in (0.0, 1.0):
            members = [0.0, 1.0, *(p[1 - axis] for p in tips if abs(p[axis] - edge) < 1e-8)]
            coordinates = sorted(set(round(value, 5) for value in members))
            midpoints = [(a + b) * 0.5 for a, b in zip(coordinates, coordinates[1:]) if b - a > 0.22]
            samples = sorted(coordinates + midpoints)
            frame = [(edge, t) if axis == 0 else (t, edge) for t in samples]
            _strand(mesh, [point(p) for p in frame], plane_normal, rng.uniform(0.0030, 0.0041))


def build_cobwebs(hall, seed):
    rng = Random(seed)
    sites = [(side, bay) for bay in (2, -2, -6, -10, -14) for side in (-1, 1)]
    sites.remove((-1, 2))
    chosen = [(-1, 2), *rng.sample(sites, 5)]
    for i, (side, bay) in enumerate(chosen, start=1):
        local = Random(rng.getrandbits(64))
        flank = 1 if i == 1 else local.choice((-1, 1))
        reach = local.uniform(1.04, 1.48)
        low = local.uniform(2.18, 2.52)
        anchors = [
            (side * 3.14, 3.17, flank * 0.47),
            (side * 4.035, local.uniform(2.86, 3.09), flank * reach),
            (side * 4.035, low, flank * (reach - 0.12)),
            (side * 3.75, low + 0.15, flank * 0.33),
        ]
        mesh = hall.mesh(f"cobweb_{i}")
        _weave(mesh, anchors, local)
        hall.place(mesh.name, "silk", (0, 0, bay), casts_shadow=False)
