"""Stamped panels with open arches and an open passenger cell. Nose points along +X."""

import math
from CoachSurface import samples as steps, blend, ease, bulge
from RunningGear import AXLES, Z

END = 2.334
NOSE = 0.898
BACK = -1.462


def shoulder(x):
    return (
        0.914
        + 0.063 * bulge(x - 1.47, 0.642)
        + 0.069 * bulge(x + 1.719, 0.666)
        - 0.105 * ease((x - 1.946) / 0.49)
    )


def width(x):
    return 0.913 + 0.023 * bulge(abs(x) - 1.41, 0.63) - 0.172 * ease((abs(x) - 1.993) / 0.447)


def flank(x, z):
    t = (z - 0.2) / 0.76
    return (
        width(x)
        - 0.061 * (2.09 * t - 1.10) ** 2
        + 0.013 * bulge(t - 0.65, 0.077)
        - 0.012 * bulge(t - 0.25, 0.158)
    )


def side(p, f, s, pickup):
    # The sill rises into the actual circular wheelhouse, then rolls inward.
    def bottom(x):
        dx = min(abs(x - c) for c in AXLES)
        if dx < 0.398:
            return Z + 0.402 * math.sqrt(max(0, 1 - (dx / 0.398) ** 2))
        return Z - 0.172 * ease((dx - 0.398) / 0.048) + 0.129 * ease((abs(x) - 2.024) / 0.308)

    def normal(x, z, inset=0):
        return (x, s * (flank(x, z) + inset), z)

    left, right = (-0.391 if pickup else -0.565), 0.867
    for a, b in [(-END, left - 0.004), (left + 0.004, right - 0.004), (right + 0.004, END)]:
        xs = set(steps(a, b, 36))
        for axle in AXLES:
            if a < axle < b:
                xs.update(axle + 0.398 * math.cos(angle) for angle in steps(0, math.pi, 62))
                for sign in (-1, 1):
                    xs.update(axle + sign * r for r in steps(0.398, 0.453, 8))
        xs = sorted({round(x, 7) for x in xs})

        def pressed(x, u):
            z = blend(bottom(x), shoulder(x), u)
            return normal(x, z, -0.008 * (1 - ease(u * 32)))

        p.sheet(
            xs, [0, 0.018, 0.037, *steps(0.061, 0.94, 23), 0.971, 0.996, 1], pressed, (0, s, 0), f.body, (2.5, 1)
        )
        p.sheet(xs, [0, 1], lambda x, t: normal(x, bottom(x), -0.008 - t * 0.151), (0, 0, -1), f.gap)
        for edge, sign in [(a, -1), (b, 1)]:
            p.sheet(
                [0, 1],
                steps(bottom(edge), shoulder(edge), 14),
                lambda t, z: normal(edge, z, -0.049 * t),
                (sign, 0, 0),
                f.rocker,
            )
    for x in (left, right):
        # Recessed dark shut-lines, continuing into the return under the sill.
        p.sheet(
            [x - 0.009, x + 0.009],
            steps(0.18, shoulder(x), 24),
            lambda u, z: normal(u, z, -0.012),
            (0, s, 0),
            f.gap,
        )
        p.hose([normal(x - 0.006, z) for z in steps(0.26, shoulder(x), 32)], 0.0025, f.rocker, 6)
    for axle in AXLES:
        # Each lip is a continuous rolled edge terminating inside the sill.
        def rim(a, r, lift):
            z = Z + r * math.sin(a)
            x = axle + r * math.cos(a)
            return normal(x, z, lift)

        sweep = steps(-0.35, math.pi + 0.35, 78)
        p.sheet(
            sweep,
            steps(0, 1, 8),
            lambda a, t: rim(a, 0.389 + 0.035 * t, 0.003 + 0.019 * math.sin(math.pi * t)),
            (0, s, 0),
            f.body,
        )
        p.hose([rim(a, 0.396, 0.017) for a in sweep], 0.0075, f.nickel, 10)
        p.sheet(sweep, [0, 1], lambda a, t: rim(a, 0.389, -0.093 * t), (0, 0, -1), f.rubber)
        p.hose([rim(a, 0.386, -0.012) for a in sweep], 0.009, f.rubber, 8)
    for z, r, m in ((0.19, 0.023, f.rocker), (0.236, 0.0125, f.nickel), (0.264, 0.0035, f.hub)):
        p.hose([normal(x, z, 0.004) for x in steps(-0.973, 0.98, 52)], r, m, 10)

    # An ivory inlay with a tapered tail, split at the actual door edges.
    def stripe(x, t):
        taper = ease((2.053 - x) / 1.45)
        height = 0.008 + 0.079 * taper + 0.05 * ease((-x - 1.15) / 1.143)
        z = 0.801 + (0.112 * ease((-x - 0.32) / 1.98)) + 0.019 * math.sin(x * 1.98) - height * (1 - t)
        return normal(x, z, 0.006)

    for a, b in [(-2.287, left - 0.005), (left + 0.005, right - 0.005), (right + 0.005, 2.054)]:
        xs = steps(a, b, 54)
        p.sheet(xs, steps(0, 1, 4), stripe, (0, s, 0), f.ivory if not pickup else f.rocker)
        for t in (0, 1):
            p.hose([stripe(x, t) for x in xs], 0.007, f.nickel, 10)
    # Pull handle with a recessed escutcheon, thumb pad, fixed posts and a key cylinder.
    x = left + 0.182
    z = 0.837
    y = flank(x, z)
    p.oval((x, s * y, z), (0.133, 0.011, 0.031), f.rocker, 10, 36)
    p.hose(
        [
            (x + dx, s * (y + dy), z + dz)
            for dx, dy, dz in [
                (-0.108, 0.002, 0),
                (-0.091, 0.033, 0.002),
                (-0.057, 0.049, 0.011),
                (0.079, 0.045, 0.011),
                (0.099, 0.037, 0.006),
                (0.12, 0.002, -0.001),
            ]
        ],
        0.013,
        f.nickel,
        14,
    )
    p.roll(
        (x - 0.086, s * y, z - 0.056), (0, s, 0), [(0, 0.018), (0.022, 0.015), (0.026, 0.012)], f.nickel, 20, True
    )
    p.box((x - 0.086, s * (y + 0.027), z - 0.056), (0.003, 0.002, 0.016), f.black)
    if s == 1:
        center = -1.953
        p.hose(
            [
                normal(center + 0.069 * math.cos(a), 0.666 + 0.066 * math.sin(a), 0.003)
                for a in steps(0, math.tau, 48)
            ],
            0.0036,
            f.gap,
            7,
        )
    for i in range(3):
        x = 0.941 + 0.054 * i
        p.hose([normal(x - 0.034 * t, 0.669 - 0.101 * t, 0.007) for t in steps(0, 1, 10)], 0.010, f.rocker, 10)
        p.hose(
            [normal(x + 0.009 - 0.034 * t, 0.676 - 0.101 * t, 0.015) for t in steps(0, 1, 10)], 0.006, f.nickel, 9
        )


def waist(x):
    return (
        0.987 + 0.019 * bulge(x - 1.26, 0.585) + 0.012 * bulge(x + 1.676, 0.542) - 0.103 * ease((x - 1.756) / 0.6)
    )


def belt_width(x):
    return 0.801 - 0.124 * ease((abs(x) - 1.895) / 0.476)


def upper(p, f, pickup):
    for s in (-1, 1):

        def roll(x, t):
            z = shoulder(x)
            a = t * math.pi * 0.5
            y = blend(flank(x, z), belt_width(x), 1 - math.cos(a))
            return x, s * y, blend(z, waist(x), math.sin(a))

        p.sheet(steps(-END, END, 136), steps(0, 1, 14), roll, (0, s, 1), f.body, (4, 0.32))
        for x in ((-0.391 if pickup else -0.565), 0.867):
            p.hose([roll(x, t) for t in steps(0, 1, 16)], 0.004, f.gap, 8)
        for front in (False, True):
            if pickup and not front:
                continue
            xs = steps(NOSE if front else -END, END if front else BACK, 60)

            def deck(x, t):
                # A shallow crown, raised shoulders and a centre spine catch separate highlights.
                gain = 1 - ease((abs(x) - 2.19) / 0.164)
                bead = 0.023 * bulge(t - 0.82, 0.088) + (0.011 * bulge(t, 0.212) if front else 0.003)
                z = waist(x) + (1 - t * t) * 0.029 + gain * bead
                return x, s * belt_width(x) * t, z

            p.sheet(xs, steps(0, 1, 28), deck, (0, 0, 1), f.body, (1, 1))
            for v, r, m in ((0.756, 0.0042, f.gap), (0.749, 0.002, f.rocker)):
                p.hose([deck(x, v) for x in xs], r, m, 8)
            p.hose([deck(xs[0] if front else xs[-1], v) for v in steps(0, 0.766, 25)], 0.004, f.gap, 8)
            if front:
                p.hose([deck(x, 0.004) for x in xs[5:]], 0.0065, f.nickel, 8)
                for j in range(19):
                    u = 0.092 + 0.024 * j
                    p.hose([deck(x, u) for x in [0.942, 0.997, 1.054]], 0.0065, f.gap, 6)
    if pickup:
        for s in (-1, 1):
            p.box((-1.388, s * 0.755, 0.819), (1.874, 0.094, 0.53), f.body)
            p.hose([(-2.325, s * 0.752, 1.078), (-0.427, s * 0.752, 1.078)], 0.022, f.nickel)
            for x in (-2.196, -1.382, -0.555):
                p.hose([(x, s * 0.758, 0.709), (x, s * 0.758, 1.081)], 0.035, f.rocker)
        for j in range(13):
            p.box((-1.39, (j - 6) * 0.108, 0.625), (1.84, 0.105, 0.056), f.leather)
            p.box((-1.39, (j - 6) * 0.108 + 0.053, 0.65), (1.84, 0.007, 0.012), f.hub)
        p.box((-2.296, 0, 0.82), (0.083, 1.54, 0.519), f.body)
        p.box((-0.502, 0, 0.846), (0.108, 1.622, 0.512), f.body)
        p.hose([(-2.335, -0.733, 1.078), (-2.335, 0.733, 1.078)], 0.019, f.nickel)
    # Floors and luggage wells stop at the firewall. There is no deck across the passenger space.
    p.box((0, 0, 0.244), (4.25, 1.168, 0.143), f.gap)
    p.box((0.056, 0, 0.385), (2.24, 1.558, 0.062), f.felt)
    p.box((0.88, 0, 0.675), (0.101, 1.602, 0.636), f.dash)
    p.box((BACK + 0.072 if not pickup else -0.381, 0, 0.686), (0.137, 1.571, 0.612), f.dash)
