"""Hand-built grille, lighting, emblems, bumpers, and stamped registration plates."""

import math
from CoachSurface import arc, samples as steps, blend
from CoachPanels import END, width, shoulder, waist, flank
from TownGeometry import lettering


def lamp(p, f, y, z, sign, r):
    center = (END * sign, y, z)
    axis = (sign, 0, 0)

    def bezel(profile, material):
        p.roll(center, axis, [(u * r, v * r) for u, v in profile], material, 72, True)

    bezel([(-0.832, 1.165), (-0.311, 1.142), (-0.028, 1.101), (0.14, 1.01)], f.body)
    bezel([(0.059, 1.028), (0.15, 1.051), (0.21, 1.046), (0.255, 1.016), (0.263, 0.961), (0.21, 0.922)], f.nickel)
    bezel([(0.205, 0.934), (0.228, 0.922), (0.237, 0.88)], f.black)
    bezel(
        [(0.213, 0.889), (0.245, 0.863), (0.277, 0.763), (0.312, 0.576), (0.351, 0.286), (0.357, 0.068)],
        f.lens if sign > 0 else f.brake,
    )
    # Pressed glass ribs and twin concentric optics.
    for j in range(-9, 10):
        u = j * 0.083
        size = math.sqrt(0.782**2 - u**2)
        path = [
            (sign * (END + r * (0.363 - 0.142 * (u * u + t * t))), y + r * u, z + r * t)
            for t in steps(-size, size, 10)
        ]
        p.hose(path, 0.00146, f.flute if sign > 0 else f.brake, 5)
    for radius in (0.526, 0.822):
        xx = sign * (END + r * (0.37 - 0.14 * radius**2))
        p.hose(
            [(xx, y + r * radius * math.sin(a), z + r * radius * math.cos(a)) for a in arc(54)],
            0.00141,
            f.hub if sign > 0 else f.signal,
            5,
        )


def mask(p, f, truck):
    for sign in (-1, 1):
        # Return the end panels to the side and the domed hood.
        x = sign * END

        def end(u, v):
            z = blend(0.312, shoulder(x), v)
            return (x, u * flank(x, z), z)

        p.sheet(steps(-1, 1, 44), steps(0, 1, 24), end, (sign, 0, 0), f.body)

        def bridge(u, t):
            z = shoulder(x)
            s = math.sin(math.pi * t * 0.5)
            w = blend(flank(x, z), 0.677, 1 - math.cos(math.pi * t * 0.5))
            return x, w * u, blend(z, waist(x) + 0.029 * (1 - u * u), s)

        p.sheet(steps(-1, 1, 56), steps(0, 1, 10), bridge, (sign, 0, 0), f.body)
        for s in (-1, 1):
            if sign > 0:
                lamp(p, f, s * 0.632, 0.736, 1, 0.132)
                p.roll(
                    (END, s * 0.66, 0.51),
                    (1, 0, 0),
                    [(-0.01, 0.054), (0.017, 0.054), (0.023, 0.048)],
                    f.nickel,
                    38,
                    True,
                )
                p.roll(
                    (END, s * 0.66, 0.51),
                    (1, 0, 0),
                    [(0.021, 0.044), (0.029, 0.04), (0.04, 0.031)],
                    f.signal,
                    36,
                    True,
                )
            else:
                for j in range(2):
                    lamp(p, f, s * (0.514 + j * 0.163), 0.749, -1, 0.074)
                p.hose(
                    [(-2.299, s * 0.71, 0.96), (-2.112, s * 0.768, 0.996), (-1.819, s * 0.79, 1.009)],
                    0.012,
                    f.nickel,
                )
            # Short stamped guards wrap over both blades.
            p.roll(
                (sign * 2.417, s * 0.441, 0.267),
                (0, 0, 1),
                [(0, 0.025), (0.029, 0.041), (0.127, 0.046), (0.214, 0.031), (0.239, 0.012)],
                f.nickel,
                28,
                True,
            )
            p.oval((sign * 2.453, s * 0.442, 0.372), (0.017, 0.037, 0.085), f.rubber, 10, 22)
        # Rounded wrap-around profile with a rubber reveal and pressed recess.
        angles = steps(-1.536, 1.536, 112)

        def bumper(u, v):
            sy = math.sin(u)
            x0 = 2.425 - 0.098 * sy**2 - 0.268 * sy**12
            return (
                sign * (x0 + 0.046 * math.cos(v) * math.cos(u)),
                0.915 * sy + 0.036 * math.cos(v) * sy,
                0.347 + 0.068 * math.sin(v),
            )

        # Two halves avoid the parametrization seam falling across the highlight.
        for a, b, n in ((-1.562, 1.571, sign), (1.571, 4.721, -sign)):
            p.sheet(angles, steps(a, b, 14), bumper, (n, 0, 0), f.nickel)
        for side in (-1, 1):
            p.oval((2.056 * sign, side * 0.914, 0.347), (0.05, 0.038, 0.068), f.nickel, 16, 28)
        p.hose([bumper(u, 0) for u in angles], 0.014, f.rubber, 10)
        p.hose([bumper(u, 0.981) for u in angles], 0.004, f.hub, 8)
        p.box((sign * 2.459, 0, 0.349), (0.033, 0.358, 0.174), f.black)
        p.box((sign * 2.478, 0, 0.35), (0.011, 0.342, 0.162), f.band)
        for yy in (-0.141, 0.141):
            for zz in (0.287, 0.413):
                p.roll((sign * 2.485, yy, zz), (sign, 0, 0), [(0, 0.007), (0.006, 0.006)], f.hub, 10, True)
        for zz in (0.277, 0.421):
            p.hose([(sign * 2.486, -0.156, zz), (sign * 2.486, 0.156, zz)], 0.003, f.rocker)

    def opening(u, v):
        return END + 0.009 + 0.027 * (1 - u * u), u * (0.436 + 0.042 * v), 0.481 + 0.304 * v + 0.019 * (1 - u * u)

    p.sheet(steps(-1, 1, 60), steps(0, 1, 8), opening, (1, 0, 0), f.gap)
    for t in (0, 1):
        p.hose([opening(u, t) for u in steps(-1, 1, 60)], 0.019, f.nickel, 14)
    for u in (-1, 1):
        p.hose([opening(u, v) for v in steps(0, 1, 12)], 0.017, f.nickel, 12)
    for i in range(1, 48):
        u = i / 24 - 1
        pts = [opening(u, t) for t in steps(0, 1, 6)]
        p.hose([(x + 0.008, y, z) for x, y, z in pts], 0.004, f.hub, 7)
    for i in range(1, 9):
        v = i / 9
        p.hose(
            [(x + 0.016, y, z) for x, y, z in (opening(u, v) for u in steps(-1, 1, 48))],
            0.009 if i in (4, 5) else 0.005,
            f.nickel,
            9,
        )
    for s in (-1, 1):
        p.hose([(2.417, 0.025 * s, 0.636), (2.406, 0.134 * s, 0.639), (2.391, 0.428 * s, 0.706)], 0.011, f.gold)
        p.hose([(2.417, 0.025 * s, 0.633), (2.397, 0.15 * s, 0.652), (2.384, 0.357 * s, 0.698)], 0.006, f.nickel)
        p.hose(
            [(-2.352, 0.062 * s, 0.714), (-2.356, 0.145 * s, 0.743), (-2.35, 0.362 * s, 0.78)], 0.006, f.nickel
        )
        p.roll(
            (-2.225, 0.569 * s, 0.204),
            (-1, 0, 0),
            [(-0.164, 0.043), (0.095, 0.042), (0.104, 0.04), (0.104, 0.033)],
            f.nickel,
            32,
            True,
        )
        p.roll((-2.328, 0.569 * s, 0.204), (-1, 0, 0), [(0, 0.033), (0.003, 0.032)], f.gap, 30, True)
    for s in (-1, 1):
        x = s * (2.399 if s > 0 else 2.348)
        z = 0.647 if s > 0 else 0.713
        p.roll((x, 0, z), (s, 0, 0), [(-0.02, 0.065), (0.008, 0.065), (0.019, 0.056)], f.nickel, 48, True)
        p.roll((x, 0, z), (s, 0, 0), [(0.018, 0.052), (0.022, 0.05)], f.rocker, 48, True)
        p.hose(
            [
                (x + 0.024 * s, -0.037, z + 0.018),
                (x + 0.024 * s, 0, z - 0.025),
                (x + 0.024 * s, 0.037, z + 0.018),
            ],
            0.0065,
            f.gold,
            9,
        )


def plates(export, name, cx, cy, direction, f, height, slope):
    codes = {
        "pear": "AC  58  K",
        "delivery": "VC  142",
        "harbor": "HT  347",
        "butter": "L  8703",
        "merlot": "RV  541",
    }
    for end in (-1, 1):
        sign = end * direction
        tag = lettering(
            export,
            name + " plate",
            f"street.auto.{name}.plate.{end}",
            codes[name],
            (cx + sign * 2.489, cy, height + 0.349),
            0.099,
            0.253,
            f.rocker,
            depth=0.0015,
        )
        tag.data.bevel_resolution = 0
        tag.data.resolution_u = 4
        tag.rotation_euler.z = sign * math.pi * 0.5
        tag.rotation_euler.y = -sign * slope
