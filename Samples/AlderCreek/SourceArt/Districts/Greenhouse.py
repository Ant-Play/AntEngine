"""Curved safety glazing, weather seals, headlining and fitted upholstery."""

import math
from CoachSurface import samples as steps, arc, blend, bulge
from CoachPanels import NOSE, BACK, waist


def greenhouse(p, f, truck):
    # Each side rail is the actual boundary for all four adjacent parts.
    fore, aft = NOSE, (-0.445 if truck else BACK)
    lead = 0.40
    rear = -0.36 if truck else -0.836
    peak = 1.533 if truck else 1.426

    def corner(front, v):
        a, b = (fore, lead) if front else (aft, rear)
        x = blend(a, b, v) + (0.032 if front else -0.053) * math.sin(math.pi * v)
        y = blend(0.797, 0.666, v) + 0.01 * math.sin(math.pi * v)
        return x, y, blend(waist(a), peak, v) + 0.013 * math.sin(math.pi * v)

    def roof(t, u):
        x = blend(rear, lead, t)
        swell = math.sin(t * math.pi)
        x += (0.061 if t > 0.5 else -0.061) * (1 - u * u) * abs(t * 2 - 1) ** 3
        a = u * 1.321
        return (
            x,
            (0.666 + 0.023 * swell) * math.sin(a) / math.sin(1.321),
            peak + (0.078 + 0.031 * swell) * (math.cos(a) - math.cos(1.321)) + 0.025 * swell,
        )

    p.sheet(steps(0, 1, 36), steps(-1, 1, 54), roof, (0, 0, 1), f.body if truck else f.ivory, (1.3, 1.4))

    def headliner(t, u):
        x, y, z = roof(t, u)
        return x, y, z - 0.043

    p.sheet(steps(0, 1, 16), steps(-1, 1, 28), headliner, (0, 0, -1), f.felt)
    for front in (True, False):
        end = 1 if front else 0
        sign = 1 if front else -1

        # Curvature across the windshield is continuous into the roof header.
        def pane(u, v):
            x, w, z = corner(front, v)
            top = roof(end, u)
            a = u * 1.321
            edge = 1 - u * u
            return (
                x + sign * edge * (0.061 * v + 0.014 * (1 - v) + 0.071 * math.sin(math.pi * v)),
                w * math.sin(a) / math.sin(1.321),
                z + 0.028 * edge * (1 - v) + (top[2] - peak) * v,
            )

        p.sheet(steps(-1, 1, 46), steps(0, 1, 22), pane, (sign, 0, 1), f.glass)
        for v, r, material in [
            (0, 0.027, f.black),
            (0.033, 0.009, f.nickel),
            (0.966, 0.017, f.black),
            (1, 0.03, f.ivory if not truck else f.body),
        ]:
            path = [pane(u, v) for u in steps(-1, 1, 46)]
            p.hose(path, r, material, 14)
        p.hose(
            [(x - sign * 0.046, y * 0.963, z - 0.045) for x, y, z in (pane(u, 1) for u in steps(-1, 1, 42))],
            0.030,
            f.dash,
        )
        p.hose(
            [(x + sign * 0.014, y, z) for x, y, z in (pane(u, 0.954) for u in steps(-1, 1, 48))], 0.007, f.nickel
        )
        if front:
            for offset in (-0.74, 0.025):

                def wiper(u, t):
                    x, y, z = pane(u, t)
                    return x + 0.012, y, z + 0.009

                p.hose([wiper(offset + 0.28 * t, 0.044 + 0.072 * t) for t in steps(0, 1, 9)], 0.007, f.hub)
                p.hose(
                    [wiper(offset + 0.05 + 0.43 * t, 0.071 + 0.108 * t) for t in steps(0, 1, 19)],
                    0.009,
                    f.black,
                    9,
                )

    for s in (-1, 1):

        def side(u, v):
            x0, y, z0 = corner(False, v)
            x1, _, z1 = corner(True, v)
            x = blend(x0, x1, u)
            bow = math.sin(math.pi * u)
            return (x, s * (y + bow * (0.004 + 0.019 * v)), blend(z0, z1, u) + bow * 0.025 * v)

        p.sheet(steps(0, 1, 36), steps(0, 1, 14), side, (0, s, 0), f.glass)
        for start, mat in [(False, f.body if truck else f.ivory), (True, f.body)]:
            # Form a broad pressed C pillar on the coupe and a narrow leading pillar.
            def pillar(t, v):
                thickness = (0.052 + 0.012 * v) if start else (0.104 if truck else 0.176 - 0.03 * v)
                u = 1 - t * thickness if start else t * thickness
                x, y, z = side(u, v)
                return x, s * (abs(y) + 0.012 + 0.012 * math.sin(t * math.pi)), z + 0.011 * (2 * v - 1)

            p.sheet(steps(0, 1, 10), steps(0, 1, 29), pillar, (0, s, 0), mat)
            for t, r, m in [(0, 0.022, mat), (1, 0.014, f.black), (0.94, 0.008, f.nickel)]:
                p.hose([pillar(t, v) for v in steps(0, 1, 35)], r, m, 14)

            def inner(t, v):
                x, y, z = pillar(t, v)
                return x, y - s * 0.046, z

            p.sheet(steps(0, 1, 10), steps(0, 1, 29), inner, (0, -s, 0), f.dash)
            for edge in (0, 1):
                p.sheet(
                    [0, 1],
                    steps(0, 1, 29),
                    lambda u, v: (pillar(edge, v)[0], pillar(edge, v)[1] - 0.046 * u * s, pillar(edge, v)[2]),
                    ((1 if start else -1) * (1 - 2 * edge), 0, 0),
                    f.dash,
                )
            if not truck and not start:
                for v in (0.318, 0.375, 0.432):
                    p.hose(
                        [(x, y + s * 0.005, z) for x, y, z in (pillar(t, v) for t in steps(0.235, 0.691, 13))],
                        0.005,
                        f.gold,
                        8,
                    )
        for v, r, mat in (
            (0.013, 0.03, f.black),
            (0.948, 0.026, f.black),
            (0.997, 0.034, f.ivory if not truck else f.body),
        ):
            p.hose([side(u, v) for u in steps(0, 1, 56)], r, mat, 16)
        for v, r, mat in ((0.021, 0.014, f.nickel), (0.934, 0.008, f.nickel), (0.981, 0.012, f.nickel)):
            p.hose([(x, y + s * 0.025, z) for x, y, z in (side(u, v) for u in steps(0, 1, 56))], r, mat, 10)
        for ux, ux1, r in [(0.782, 0.92, 0.015)] if truck else [(0.376, 0.215, 0.018), (0.843, 0.92, 0.012)]:
            path = [side(blend(ux, ux1, t), t) for t in steps(0.008, 0.97, 22)]
            p.hose(path, r, f.black, 10)
            p.hose([(x, y + s * r * 0.87, z) for x, y, z in path], r * 0.56, f.nickel, 10)
        p.oval((0.695, s * 0.847, 0.976), (0.068, 0.042, 0.029), f.nickel, 10, 24)
        # Mirror stalk, rolled housing and recessed reflective surface.
        p.hose(
            [(0.672, s * 0.818, 0.975), (0.737, s * 0.868, 1.052), (0.742, s * 0.99, 1.092)], 0.013, f.nickel, 12
        )
        p.oval((0.763, s * 0.991, 1.131), (0.049, 0.076, 0.065), f.body)
        p.roll(
            (0.711, s * 0.995, 1.129),
            (-1, -s * 0.33, 0),
            [(-0.012, 0.064), (0.017, 0.068), (0.023, 0.06)],
            f.nickel,
            42,
            True,
        )
        p.roll((0.711, s * 0.995, 1.129), (-1, -s * 0.33, 0), [(0.022, 0.058), (0.024, 0.058)], f.hub, 42, True)


def upholstery(p, f, truck):
    for s in (-1, 1):
        # A door card, upper capping, inset armrest and window winder.
        a = -0.377 if truck else -1.35
        p.box(((a + 0.89) * 0.5, s * 0.805, 0.645), (0.89 - a, 0.10, 0.665), f.rocker)
        p.box(((a + 0.89) * 0.5, s * 0.754, 0.657), (0.89 - a, 0.042, 0.556), f.leather)
        for z, r, mat in ((0.948, 0.037, f.dash), (0.905, 0.008, f.nickel), (0.624, 0.006, f.piping)):
            p.hose([(a, s * 0.74, z), (0.876, s * 0.74, z)], r, mat)
        for j in range(15):
            x = -0.304 + j * 0.067
            p.hose([(x, s * 0.732, 0.666), (x, s * 0.732, 0.864)], 0.005, f.piping, 6)
        p.oval((0.032, s * 0.716, 0.741), (0.26, 0.096, 0.039), f.rocker, 10, 32)
        p.hose([(0.392, s * 0.721, 0.799), (0.321, s * 0.696, 0.838), (0.303, s * 0.666, 0.842)], 0.012, f.nickel)
        p.oval((0.302, s * 0.668, 0.846), (0.022, 0.019, 0.021), f.ivory)
    for seat in [-0.155] if truck else [-0.175, -0.975]:
        for s in (-1, 1):
            y = s * 0.343
            p.oval((seat + 0.127, y, 0.593), (0.302, 0.325, 0.12), f.leather, 16, 38)
            for side in (-1, 1):
                p.oval((seat - 0.061, y + side * 0.257, 0.87), (0.107, 0.065, 0.306), f.leather, 18, 24)

            # Ribbed cushion and padded return over the seatback.
            def back(u, t):
                z = 0.597 + 0.564 * t + 0.034 * (1 - u * u)
                x = seat - 0.146 * t + 0.045 * (1 - u * u) + 0.009 * math.cos(11 * math.pi * u)
                return x, y + 0.267 * u, z

            p.sheet(steps(-1, 1, 88), steps(0, 1, 17), back, (1, 0, 0), f.piping)
            p.sheet(
                steps(-1, 1, 18),
                steps(0, 1, 9),
                lambda u, t: (seat - 0.099 - 0.13 * t, y + 0.27 * u, 0.586 + 0.573 * t + 0.032 * (1 - u * u)),
                (-1, 0, 0),
                f.leather,
            )
            p.oval((seat - 0.172, y, 1.151), (0.102, 0.317, 0.101), f.leather, 16, 48)
            for side in (-1, 1):

                def return_face(u, t):
                    x, yy, z = back(side, t)
                    return blend(x, seat - 0.099 - 0.13 * t, u), yy + side * 0.018 * math.sin(math.pi * u), z

                p.sheet(steps(0, 1, 10), steps(0, 1, 15), return_face, (0, side, 0), f.leather)
            for t in (0.77, 0.82):
                p.hose([back(u, t) for u in steps(-1, 1, 68)], 0.004, f.ivory, 6)
            p.hose(
                [(seat - 0.111, y + 0.278 * u, 1.144 + 0.088 * (1 - u * u)) for u in steps(-1, 1, 24)],
                0.006,
                f.piping,
                8,
            )
            if truck:
                p.box((seat - 0.165, y, 0.891), (0.095, 0.623, 0.588), f.leather)
    p.box((0.696, 0, 0.833), (0.38, 1.507, 0.257), f.rocker)
    p.oval((0.701, 0, 0.977), (0.274, 0.795, 0.055), f.dash, 15, 60)
    for z in (0.761, 0.939):
        p.hose([(0.499, -0.757, z), (0.499, 0.757, z)], 0.009, f.nickel)
    for j in range(8):
        p.hose([(0.49, -0.135, 0.828 + j * 0.012), (0.49, 0.12, 0.828 + j * 0.012)], 0.0035, f.nickel, 7)
    for y, r in ((0.388, 0.113), (0.224, 0.055), (0.554, 0.055)):
        center = (0.504, y, 0.939)
        p.roll(
            center,
            (-1, 0, 0),
            [(0, r + 0.014), (0.054, r + 0.009), (0.065, r), (0.058, r - 0.008)],
            f.nickel,
            64,
            True,
        )
        p.roll(center, (-1, 0, 0), [(0.058, r - 0.012), (0.063, r - 0.011)], f.black, 52, True)
        for a in steps(-0.74, 3.88, 19):
            p.hose(
                [(0.438, y + (r - u) * math.cos(a), 0.939 + (r - u) * math.sin(a)) for u in (0.016, 0.026)],
                0.0017,
                f.dial,
                5,
            )
        p.hose([(0.433, y, 0.939), (0.433, y + 0.45 * r, 0.939 + 0.65 * r)], 0.003, f.signal, 6)

    # Tilted three-spoke steering wheel, horn ring, column and stalks.
    def wheel(angle, r):
        return (
            0.258 + 0.446 * r * math.sin(angle),
            0.389 + r * math.cos(angle),
            1.017 + 0.895 * r * math.sin(angle),
        )

    p.hose([(0.484, 0.389, 0.845), (0.245, 0.389, 1.027)], 0.039, f.dash)
    for r, w, m in ((0.205, 0.015, f.ivory), (0.204, 0.006, f.nickel), (0.147, 0.005, f.nickel)):
        p.hose([wheel(a, r) for a in arc(84)], w, m, 12)
    for a in (-math.pi / 2, 0.16, math.pi - 0.16):
        for u in (-0.037, 0.037):
            p.hose([wheel(a + u, r) for r in (0.03, 0.109, 0.205)], 0.006, f.nickel, 9)
    p.roll(
        (0.258, 0.389, 1.017),
        (-0.895, 0, 0.446),
        [(-0.034, 0.041), (0.023, 0.057), (0.039, 0.049)],
        f.nickel,
        36,
        True,
    )
    p.roll((0.258, 0.389, 1.017), (-0.895, 0, 0.446), [(0.035, 0.039), (0.05, 0.032)], f.rocker, 36, True)
    p.hose([(0.138, 0, 0.396), (0.161, 0, 0.684), (0.071, 0, 0.78)], 0.013, f.nickel)
    p.oval((0.065, 0, 0.793), (0.032, 0.036, 0.029), f.ivory)
    p.hose([(0.341, 0, 1.413), (0.305, 0, 1.295)], 0.009, f.nickel)
    p.oval((0.293, 0, 1.298), (0.025, 0.127, 0.039), f.dash, 12, 30)
