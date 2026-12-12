"""Twelve-lancet rose for the candle hall, built in local XY facing +Z."""

from math import cos, sin, tau


def build_window(mesh, place):
    materials = ("stone", "iron", "gold", "lapis", "ice", "amber")
    parts = {key: mesh("rose_" + key) for key in materials}

    def polar(r, a, z):
        # Angles count lancets, so a half-step lands between two ribs.
        return r * cos(a * tau / 12), r * sin(a * tau / 12), z

    def kite(key, r, a, length, width, z):
        parts[key].face(
            polar(r - length, a, z), polar(r, a - width, z), polar(r + length, a, z), polar(r, a + width, z)
        )

    def molding(key, steps, profile):
        for i in range(steps):
            a, b = 12 * i / steps, 12 * (i + 1) / steps
            if key == "stone":
                a += 0.009 if i % 2 == 0 else 0
                b -= 0.009 if i % 2 else 0
            for (r, z), (s, h) in zip(profile, profile[1:]):
                parts[key].face(polar(r, a, z), polar(s, a, h), polar(s, b, h), polar(r, b, z))

    def quatrefoil(a):
        x, y, _ = polar(1.157, a, 0)

        def local(radius, angle, z):
            dx, dy, _ = polar(radius, a + angle, z)
            return x + dx, y + dy, z

        for j in range(12):
            parts["lapis"].face((x, y, 0.012), local(0.191, j, 0.012), local(0.191, j + 1, 0.012))
        for j in range(0, 12, 3):
            parts["ice"].face(
                local(0.048, j, 0.03),
                local(0.114, j - 1, 0.03),
                local(0.173, j, 0.03),
                local(0.114, j + 1, 0.03),
            )
        parts["amber"].face(*(local(0.061, j, 0.049) for j in range(0, 12, 3)))

    # Recessed iron shows through the joints as dark leading.
    rim = 1.6499
    for i in range(48):
        parts["iron"].face((0, 0, 0), polar(rim, i / 4, 0), polar(rim, (i + 1) / 4, 0))
    molding("stone", 48, [(1.44, 0.038), (1.51, 0.156), (1.60, 0.14), (rim, 0)])
    molding("gold", 48, [(1.365, 0.035), (1.397, 0.112), (1.43, 0.035)])
    molding("gold", 24, [(0.338, 0.045), (0.376, 0.139), (0.412, 0.045)])

    # Taper the blue panes toward each end of the lancet.
    edges = [(0.434, 0.158), (0.54, 0.342), (0.78, 0.411), (0.925, 0.363), (1.017, 0.242), (1.102, 0.044)]
    for i in range(12):
        kite("gold", 1.55, i, 0.049, 0.083, 0.17)
        quatrefoil(i + 0.5)
        for (r, w), (s, v) in zip(edges, edges[1:]):
            parts["lapis"].face(
                polar(r, i - w, 0.012),
                polar(s, i - v, 0.012),
                polar(s, i + v, 0.012),
                polar(r, i + w, 0.012),
            )
        kite("iron", 0.764, i, 0.303, 0.333, 0.032)
        kite("ice", 0.764, i, 0.251, 0.254, 0.044)
        kite("lapis", 0.764, i, 0.115, 0.105, 0.056)
        kite("amber", 1.234, i, 0.106, 0.152, 0.024)
        kite("gold", 0.683, i + 0.5, 0.235, 0.046, 0.075)

        # Raised brass cusps follow the leaded arch on both sides.
        for side in (-1, 1):
            for (r, w), (s, v) in zip(edges[2:], edges[3:]):
                a, b = i + side * (w + 0.031), i + side * (v + 0.031)
                parts["gold"].face(
                    polar(r, a - 0.024, 0.064),
                    polar(s, b - 0.024, 0.064),
                    polar(s, b + 0.024, 0.064),
                    polar(r, a + 0.024, 0.064),
                )

        # A radiating sun with alternating facets around the central jewel.
        parts["amber"].face(
            polar(0.063, i, 0.06),
            polar(0.171, i - 0.444, 0.06),
            polar(0.321, i, 0.06),
            polar(0.171, i + 0.444, 0.06),
        )
        parts["ice"].face(
            polar(0.207, i + 0.5, 0.046), polar(0.312, i + 0.166, 0.046), polar(0.312, i + 0.834, 0.046)
        )
        parts["ice"].face((0, 0, 0.12), polar(0.093, i, 0.083), polar(0.093, i + 1, 0.083))

    for key in materials:
        place("rose_" + key, key, (0, 0, 0))
