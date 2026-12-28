"""Orchards, rail-side workshops, power line and the road out of town."""

import math
import random

from Foothills import grade
from MarketRow import finish
from Orchard import needles, spruce, tussock
from StreetSurfaces import material
from TownGeometry import Part, lettering


def roadside(export, palette, walls):
    zinc = palette.plain("Blackened lamp castings", (0.048, 0.069, 0.064), 0.43, 0.61)
    russet = palette.plain("Fire hydrant oxide red", (0.62, 0.057, 0.018), 0.372, 0.15)
    sage = palette.plain("Municipal sage", (0.099, 0.185, 0.123), 0.53, 0.23)
    brass = palette.plain("Satin gold", (0.634, 0.373, 0.116), 0.35, 0.8)
    worn = palette.plain("Worn traffic reflector", (0.933, 0.833, 0.63), 0.7)
    wood = material(palette, "Aged utility poles", "timber", 1.0, 126, size=512)
    cable = palette.plain("Suspended line jacket", (0.016, 0.019, 0.014), 0.7)
    parts = Part("Fireplugs, letter post and parking meters", "street.fittings")
    for x, y in ((6.9, -2.42), (16.38, -10.48), (-15.48, -2.31), (-7.29, -2.32)):
        parts.turned(
            (x, y, 0.021),
            [
                (0.159, 0),
                (0.158, 0.063),
                (0.116, 0.097),
                (0.11, 0.461),
                (0.128, 0.542),
                (0.145, 0.586),
                (0.13, 0.629),
                (0.08, 0.707),
                (0.037, 0.72),
            ],
            russet,
            24,
        )
        for z in (0.107, 0.613):
            parts.turned((x, y, z), [(0.144, 0), (0.148, 0.019), (0.139, 0.031)], zinc, 20)
        for dx, dy in ((1, 0), (-1, 0), (0, -1)):
            parts.tube([(x, y, 0.442), (x + dx * 0.172, y + dy * 0.172, 0.442)], 0.083, russet, 14)
            parts.tube(
                [(x + dx * 0.154, y + dy * 0.154, 0.442), (x + dx * 0.187, y + dy * 0.187, 0.442)],
                0.066,
                brass,
                12,
            )
        parts.turned((x, y, 0.725), [(0.042, 0), (0.041, 0.056)], zinc, 6)
        walls.append(((x, y, 0.406), (0.36, 0.36, 0.782)))
    for j, x in enumerate((-21.4, -15.16, -3.82, 3.14, 11.35, 16.21, 22.09, 26.1, 31.18)):
        y = -2.593 if j % 3 else -10.306
        parts.turned(
            (x, y, 0.026),
            [
                (0.117, 0),
                (0.116, 0.026),
                (0.084, 0.047),
                (0.052, 0.10),
                (0.052, 0.128),
                (0.039, 0.16),
                (0.033, 0.921),
                (0.047, 0.95),
                (0.05, 1.09),
            ],
            zinc,
            40,
        )
        for level, r in ((0.155, 0.051), (0.946, 0.043), (1.054, 0.062)):
            parts.turned((x, y, level), [(r, 0), (r + 0.004, 0.006), (r + 0.004, 0.018), (r, 0.021)], brass, 32)
        parts.turned(
            (x, y, 1.055),
            [
                (0.076, 0),
                (0.097, 0.031),
                (0.105, 0.064),
                (0.106, 0.209),
                (0.101, 0.24),
                (0.086, 0.263),
                (0.065, 0.281),
                (0.031, 0.292),
            ],
            sage,
            48,
        )
        parts.tube([(x, y, 1.235), (x, y - 0.09, 1.235)], 0.094, zinc, 48)
        parts.tube([(x, y - 0.089, 1.235), (x, y - 0.104, 1.235)], 0.087, brass, 48)
        parts.tube([(x, y - 0.102, 1.235), (x, y - 0.111, 1.235)], 0.077, worn, 48)
        for i in range(21):
            u = math.pi * (0.071 + 0.858 * i / 20)
            parts.tube(
                [
                    (x + r * math.cos(u), y - 0.112, 1.235 + r * math.sin(u))
                    for r in (0.044 if i % 5 == 0 else 0.054, 0.068)
                ],
                0.002,
                zinc,
                6,
            )
        parts.tube([(x, y - 0.113, 1.227), (x - 0.022, y - 0.113, 1.286)], 0.004, russet, 9)
        parts.tube([(x, y - 0.111, 1.227), (x, y - 0.125, 1.227)], 0.009, zinc, 12)
        parts.box((x, y - 0.104, 1.118), (0.064, 0.026, 0.04), zinc)
        parts.box((x, y - 0.118, 1.12), (0.043, 0.006, 0.006), brass)
        walls.append(((x, y, 0.71), (0.185, 0.21, 1.38)))
    finish(parts, export, 0)
    wires = Part("Pole-top insulators and sagging conductors", "street.utility", 1.1)
    runs = ((-26.7, -15.61, -4.1, 8.17, 21.64, 34.1, 45.5), (-24.9, -7.55, 8.4, 24.38, 36.2))
    for j, run in enumerate(runs):
        y = 9.41 if j == 0 else -23.5
        for x in run:
            wires.turned((x, y, -0.34), [(0.157, 0), (0.133, 2.22), (0.094, 8.41)], wood, 12)
            walls.append(((x, y, 0.83), (0.245, 0.245, 2.23)))
            for z in (6.97, 7.79):
                wires.box((x, y, z), (0.121, 2.19, 0.124), wood)
                for side in (-1, 1):
                    wires.tube([(x, y, z - 0.63), (x, y + side * 0.809, z)], 0.033, zinc, 6)
                    wires.turned(
                        (x, y + side * 0.872, z),
                        [(0.047, 0), (0.077, 0.12), (0.071, 0.201), (0.033, 0.222)],
                        sage,
                        10,
                    )
            wires.turned(
                (x, y - 0.26, 5.38), [(0.173, 0), (0.195, 0.056), (0.197, 0.609), (0.213, 0.68)], zinc, 12
            )
        for i, (a, b) in enumerate(zip(run, run[1:])):
            for offset, h, dip in (
                (-0.87, 8.01, 0.42),
                (0.87, 8.01, 0.515),
                (-0.87, 7.19, 0.48),
                (0, 5.272, 0.392),
            ):
                points = []
                for index in range(13):
                    t = index / 12
                    points.append((a + (b - a) * t, y + offset, h - 4 * t * (1 - t) * dip))
                wires.tube(points, 0.014 if h > 6 else 0.021, cable, 5)
    finish(wires, export, 0)


def mill(export, palette, walls):
    plank = material(palette, "Barn weatherboards", "clay", 0.9, 207, (0.363, 0.070, 0.039), size=512)
    plaster = material(palette, "Hay loft filler", "clay", 0.9, 207, (0.69, 0.54, 0.26), size=512)
    shingles = palette.plain("Graphite slate", (0.061, 0.089, 0.113), 0.662, 0.23)
    zinc = palette.plain("Galvanized roof seams", (0.196, 0.203, 0.182), 0.49, 0.52)
    dark = palette.plain("Factory window", (0.038, 0.077, 0.103), 0.263, 0.355)
    cream = palette.plain("Barn lettering", (0.868, 0.72, 0.491), 0.74)
    # The mill and depot terminate the road vistas without blocking the detour through the field.
    for n, (x, y, width, length, height, rise) in enumerate(
        [
            (26.97, -21.74, 6.62, 8.01, 4.17, 2.00),
            (33.32, -20.12, 5.82, 6.15, 3.92, 1.94),
            (-20.27, 12.58, 8.20, 7.81, 4.55, 2.21),
            (-9.59, 17.88, 8.33, 6.4, 5.09, 1.99),
            (6.81, 16.54, 8.2, 6.2, 4.48, 2.6),
            (-31.63, -0.55, 8.58, 11.4, 5.32, 2.01),
            (45.55, -2.82, 10.08, 11.8, 6.92, 2.09),
            (-34.06, -21, 7.65, 8.66, 5.01, 2.23),
        ]
    ):
        p = Part("Gabled rail workshops " + str(n + 1), f"street.depot.{n}", 1.6)
        front = y
        side = width * 0.5
        color = plank if n % 3 else plaster
        p.box((x, front + length / 2, (height - 0.56) / 2), (width, length, height + 0.56), color)
        walls.append(((x, front + length / 2, (height - 0.56) / 2), (width, length, height + 0.56)))
        for sign in (-1, 1):
            points = [
                (x, front - 0.40, height + rise),
                (x + sign * (side + 0.29), front - 0.40, height - 0.15),
                (x + sign * (side + 0.29), front + length + 0.4, height - 0.15),
                (x, front + length + 0.4, height + rise),
            ]
            p.panel(points[::sign], shingles)
            for j in range(18):
                yy = front - 0.40 + (length + 0.8) * j / 17
                p.tube(
                    [(x, yy, height + rise + 0.012), (x + sign * (side + 0.29), yy, height - 0.139)],
                    0.021,
                    zinc,
                    6,
                )
            p.box(
                (x + sign * (side + 0.272), front + length / 2, height - 0.178),
                (0.104, length + 0.87, 0.167),
                cream,
            )
            for k in range(6):
                yy = front + 0.67 + k * (length - 1.34) / 5
                p.box((x + sign * (side + 0.04), yy, height * 0.563), (0.123, 0.961, 1.68), cream)
                p.box((x + sign * (side + 0.08), yy, height * 0.563), (0.101, 0.832, 1.518), dark)
                p.box((x + sign * (side + 0.14), yy, height * 0.563), (0.068, 0.053, 1.541), cream)
                p.box((x + sign * (side + 0.14), yy, height * 0.563), (0.079, 0.872, 0.071), cream)
        for sign in (-1, 1):
            yy = front if sign < 0 else front + length
            outline = [
                (x - side, yy, height - 0.102),
                (x + side, yy, height - 0.102),
                (x, yy, height + rise - 0.01),
            ]
            p.panel(outline[::-sign], color)
            for u in outline[:2]:
                p.tube([u, outline[2]], 0.081, cream, 8)
            p.box((x, yy + 0.05 * sign, 1.54), (3.473, 0.137, 3.46), shingles)
            for dx in (-1, 1):
                p.box((x + dx * 1.666, yy + 0.141 * sign, 1.52), (0.153, 0.114, 3.51), cream)
                p.tube([(x + dx * 1.55, yy + 0.132 * sign, 0.039), (x, yy + 0.132 * sign, 3.14)], 0.057, zinc, 6)
            p.box((x, yy + 0.138 * sign, 3.36), (3.78, 0.096, 0.142), cream)
        p.turned(
            (x - 0.29, front + length * 0.685, height + 0.27),
            [(0.186, 0), (0.177, rise + 1.19), (0.237, rise + 1.25)],
            zinc,
            12,
        )
        finish(p, export, 0)
    silos = Part("Feed mill silos, head house and elevator", "street.feedmill", 1.65)
    for i in range(3):
        x = 37.22 + i * 2.66
        y = 5.68
        silos.turned(
            (x, y, -0.39), [(1.27, 0), (1.27, 8.22), (1.344, 8.28), (0.277, 9.42), (0.26, 9.72)], zinc, 28
        )
        for j in range(16):
            z = 0.209 + 0.489 * j
            silos.turned((x, y, z), [(1.276, 0), (1.292, 0.033), (1.276, 0.067)], shingles, 28)
        walls.append(((x, y, 4.05), (2.412, 2.412, 8.92)))
    silos.box((41, 7.47, 5.2), (2.08, 2.4, 11.12), plank)
    silos.box((41, 7.47, 11.36), (2.64, 2.97, 1.624), plaster)
    silos.box((41, 7.47, 12.23), (2.95, 3.16, 0.135), shingles)
    lettering(
        export,
        "Elevator name",
        "street.elevator.name",
        "ALDER  MILL",
        (41, 5.942, 11.419),
        0.485,
        2.436,
        plank,
        depth=0.011,
    )
    walls.append(((41, 7.47, 5.2), (2.08, 2.4, 11.12)))
    finish(silos, export, 0)


def approaches(export, palette, walls):
    rng = random.Random(29473)
    blacktop = material(palette, "Outlying roadbed", "concrete", 1.65, 402, (0.169, 0.181, 0.202), size=512)
    gravel = palette.plain("Roadside decomposed granite", (0.237, 0.181, 0.099), 0.96)
    stripe = palette.plain("County road ochre", (0.526, 0.31, 0.03), 0.89)
    trunk = palette.plain("Forest bark", (0.097, 0.066, 0.041), 0.93)
    boughs = needles(palette)
    grasses = [
        palette.plain("Wild oat " + str(i), tone, 0.912, double=True)
        for i, tone in enumerate(((0.124, 0.148, 0.038), (0.266, 0.205, 0.066), (0.214, 0.231, 0.071)))
    ]
    verges = random.Random(3562)
    guard = palette.plain("Patinated road barrier", (0.26, 0.271, 0.229), 0.56, 0.69)
    for side, x in [(-1, -25), (1, 35)]:
        road = Part("Two lane county road into the orchard", f"street.approach.{side}", 7.3)
        lead = 3.4 if side < 0 else 2.8
        radius = 13.25

        def corner(index, offset, lift):
            distance = 0.81 * index
            turn = max(0, distance - lead)
            angle = min(turn / radius, math.pi * 0.5)
            xx = x + side * (min(distance, lead) + (radius + offset) * math.sin(angle))
            yy = -6.45 - radius + (radius + offset) * math.cos(angle) - max(0, turn - math.pi * radius * 0.5)
            crown = -0.150 + 0.038 * (1 - abs(offset) / 3.45)
            # Ease onto the valley grade outside the built street. The adjoining field
            # stays walkable through the turn and the far end disappears behind pines.
            weight = min(1.0, distance / 6.0)
            road_z = crown * (1 - weight) + (float(grade(xx, yy)) + 0.11) * weight
            return xx, yy, road_z + lift

        for k in range(40):
            for left, right, mat, offset in (
                (-3.85, -3.45, gravel, -0.012),
                (-3.45, 0, blacktop, 0),
                (0, 3.45, blacktop, 0),
                (3.45, 3.85, gravel, -0.012),
                (-0.045, 0.045, stripe, 0.006),
            ):
                pts = [
                    corner(k, left, offset),
                    corner(k + 1, left, offset),
                    corner(k + 1, right, offset),
                    corner(k, right, offset),
                ]
                uv = [
                    (k * 0.104, left * 0.124),
                    ((k + 1) * 0.104, left * 0.124),
                    ((k + 1) * 0.104, right * 0.124),
                    (k * 0.104, right * 0.124),
                ]
                road.panel(pts[::side], mat, uv[::side])
        for level in (0.416, 0.547):
            road.tube([corner(k, 3.641, level) for k in range(4, 28)], 0.067, guard, 8)
        for k in range(4, 28, 2):
            road.tube([corner(k, 3.79, -0.19), corner(k, 3.79, 0.596)], 0.084, trunk, 7)
            anchor = corner(k, 3.69, 0.248)
            walls.append((anchor, (0.61, 0.65, 0.807)))
            road.box(corner(k, 3.655, 0.675), (0.153, 0.156, 0.153), stripe)
        for bank in (-1, 1):
            for j in range(118):
                xx, yy, _ = corner(verges.uniform(1, 39.8), bank * verges.uniform(4.04, 5.69), 0)
                tussock(road, xx, yy, float(grade(xx, yy)), verges, grasses)
        finish(road, export, 0)
    patches = [
        (-38, 7, 12, 28),
        (-42, -22, 11, 19),
        (-23, 23, 14, 17),
        (-4, 32, 13, 18),
        (10, 40, 5, 14),
        (52, 18, 4, 18),
        (57, -0.9, 6, 18),
        (38, -29, 9, 20),
        (9, -32, 19, 24),
        (-21, -31, 10, 19),
        (28, -38, 14, 13),
        (-12, 46, 13, 17),
        (59, -9, 4.4, 23),
        (-50, -11, 3.6, 24),
        (32, -13, 5, 14),
        (-24, 4, 2.3, 12),
        (-4, 17, 3, 8),
        (16, 20, 1, 6),
        (11, 19, 1.6, 8),
    ]
    for i, (x, y, radius, count) in enumerate(patches):
        grove = Part("Pine belt and orchard windbreak", f"street.pine-belt.{i:02}", 1.3)
        for tree in range(count):
            xx, yy = x + rng.uniform(-radius, radius), y + rng.uniform(-4.8, 4.8)
            if i < 12 and ((-28 < xx < 51 and -24 < yy < 14) or (16 < xx < 48 and yy > 12)):
                continue
            if (i == 14 and yy < -12.22) or (i == 15 and xx < -25):
                continue
            if 14 < xx < 19 and yy < 15:
                continue
            # Keep the lane and both shoulders free all the way round the bend.
            offset = max(-28.4 - xx, xx - 37.8, 0)
            if abs(math.hypot(offset, max(0, yy + 19.70)) - 13.25) < 4.39:
                continue
            if any(
                abs(xx - center[0]) < size[0] * 0.5 + 0.2 and abs(yy - center[1]) < size[1] * 0.5 + 0.2
                for center, size in walls
                if size[2] > 2.5
            ):
                continue
            bottom = float(grade(xx, yy))
            h = rng.uniform(4.0, 11.52)
            spruce(grove, (xx, yy, bottom), h, trunk, boughs, 3319 + i * 100 + tree)
            for _ in range(4):
                u = xx + verges.uniform(-0.91, 0.91)
                v = yy + verges.uniform(-0.91, 0.91)
                # One cut of wild oats per patch, so each grove has a single grass section.
                tussock(grove, u, v, float(grade(u, v)), verges, [grasses[i % len(grasses)]])
            if -40 < xx < 48 and -35 < yy < 42:
                walls.append(((xx, yy, bottom + 1.02), (0.24, 0.24, 2.23)))
        if grove.faces:
            finish(grove, export, 0)
