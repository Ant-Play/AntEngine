"""Whitewall radials with siped tread, stamped steel rims and pressed centre caps."""

import math

from CoachSurface import arc, samples

AXLES = (-1.404, 1.414)
TRACK = 0.806
Z = 0.351


def wheels(p, f, pickup):
    patches = []
    for axle in AXLES:
        p.roll((axle, 0, Z), (0, 1, 0), [(-0.799, 0.044), (0.799, 0.044)], f.gap, 18, True)
        for side in (-1, 1):
            y = side * TRACK

            def spindle(x, z, profile, mat, n=80, cap=False):
                p.roll((axle + x, y, Z + z), (0, side, 0), profile, mat, n, cap)

            a = len(p.vertices)
            profile = [
                (-0.091, 0.17),
                (-0.098, 0.223),
                (-0.108, 0.279),
                (-0.104, 0.298),
                (-0.096, 0.322),
                (-0.084, 0.336),
                (-0.072, 0.343),
                (-0.060, 0.344),
            ]
            for t in (-0.049, -0.016, 0.016, 0.049):
                profile.extend([(t - 0.003, 0.344), (t - 0.002, 0.339), (t + 0.002, 0.339), (t + 0.003, 0.344)])
            profile.extend(
                [
                    (0.064, 0.344),
                    (0.079, 0.341),
                    (0.091, 0.333),
                    (0.103, 0.312),
                    (0.109, 0.283),
                    (0.107, 0.249),
                    (0.102, 0.21),
                    (0.091, 0.192),
                    (0.081, 0.175),
                ]
            )
            spindle(0, 0, profile, f.rubber, 128)
            for j in range(84):
                for k in range(5):
                    low = (-0.082, -0.046, -0.013, 0.019, 0.052)[k]
                    high = (-0.052, -0.019, 0.013, 0.046, 0.082)[k]
                    start = len(p.vertices)
                    for r, shrink in ((0.341, 0), (0.349, 0.0028)):
                        for across in (low, high):
                            for u in (shrink, 0.060 - shrink):
                                theta = (j * math.tau / 84 + u + abs(across) * 0.54 + 0.027 * (k % 2)) * side
                                radius = r - max(abs(across) - 0.057, 0) * 0.17
                                p.vertices.append(
                                    (
                                        axle + math.cos(theta) * radius,
                                        y + side * across,
                                        Z + math.sin(theta) * radius,
                                    )
                                )
                    for ids in ((4, 6, 7, 5), (0, 2, 6, 4), (1, 5, 7, 3), (0, 4, 5, 1), (2, 3, 7, 6)):
                        p.face([start + i for i in ids], f.tread)
            patches.append((a, len(p.vertices)))
            spindle(
                0,
                0,
                [(0.108, 0.279), (0.112, 0.277), (0.114, 0.253), (0.112, 0.236), (0.107, 0.234)],
                f.band if not pickup else f.tread,
                112,
            )
            for r, j in ((0.218, 0.109), (0.28, 0.109), (0.291, 0.108), (0.3, 0.106), (0.32, 0.1)):
                spindle(0, 0, [(j - 0.003, r + 0.002), (j + 0.002, r), (j - 0.003, r - 0.002)], f.tread, 104)
            spindle(
                0,
                0,
                [
                    (-0.104, 0.196),
                    (0.086, 0.196),
                    (0.096, 0.201),
                    (0.100, 0.208),
                    (0.108, 0.207),
                    (0.11, 0.201),
                    (0.106, 0.193),
                    (0.095, 0.188),
                    (0.078, 0.175),
                    (0.076, 0.152),
                    (0.08, 0.14),
                    (0.094, 0.132),
                    (0.096, 0.096),
                ],
                f.nickel,
                96,
                True,
            )
            spindle(
                0,
                0,
                [(0.079, 0.154), (0.084, 0.151), (0.096, 0.13), (0.098, 0.122), (0.105, 0.103)],
                f.body,
                96,
                True,
            )
            spindle(
                0,
                0,
                [
                    (0.101, 0.121),
                    (0.106, 0.118),
                    (0.12, 0.112),
                    (0.136, 0.094),
                    (0.142, 0.061),
                    (0.143, 0.051),
                    (0.14, 0.04),
                    (0.145, 0.022),
                ],
                f.nickel,
                96,
                True,
            )
            spindle(0, 0, [(0.14, 0.04), (0.145, 0.039), (0.148, 0.035)], f.gold, 48, True)
            spindle(0, 0, [(0.148, 0.031), (0.152, 0.029)], f.rocker, 48, True)
            for j in range(12):
                a = math.tau * j / 12
                x, z = math.cos(a), math.sin(a)
                spindle(0.161 * x, 0.161 * z, [(0.075, 0.016), (0.086, 0.015), (0.089, 0.012)], f.hub, 20, True)
                spindle(0.161 * x, 0.161 * z, [(0.088, 0.011), (0.0895, 0.011)], f.gap, 20, True)
                if j % 2:
                    spindle(0.116 * x, 0.116 * z, [(0.108, 0.01), (0.119, 0.01), (0.122, 0.008)], f.hub, 6, True)
            p.hose(
                [(axle + 0.169, y + 0.078 * side, Z + 0.032), (axle + 0.158, y + 0.115 * side, Z + 0.026)],
                0.005,
                f.black,
                8,
            )
            # Dark barrel and recessed return. The exterior sheet has a real wheel cutout.
            for radius, mat in ((0.373, f.gap), (0.389, f.rubber)):
                p.sheet(
                    samples(-0.40, math.pi + 0.40, 52),
                    [0.604, 0.891],
                    lambda a, b: (axle + radius * math.cos(a), side * b, Z + radius * math.sin(a)),
                    (0, 0, -1),
                    mat,
                )
            p.roll((axle, 0.592 * side, Z), (0, side, 0), [(0, 0.327), (0.022, 0.327)], f.gap, 48, True)
    return patches
