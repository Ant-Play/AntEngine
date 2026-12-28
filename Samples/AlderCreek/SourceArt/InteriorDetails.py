"""Redbird counter service and Orpheum theater furnishings, in each building's local axes."""

import math
import random

from DistrictGeometry import ellipsoid
from MarketRow import finish
from StreetSurfaces import material
from TownGeometry import Part, lettering


def tableware(part, location, china, coffee, cutlery):
    x, y, z = location
    part.turned(location, [(0.11, 0), (0.143, 0.014), (0.143, 0.023), (0.086, 0.027)], china, 28)
    part.turned(
        (x, y, z + 0.028),
        [(0.046, 0), (0.052, 0.014), (0.069, 0.118), (0.066, 0.123), (0.058, 0.121)],
        china,
        24,
    )
    part.turned((x, y, z + 0.145), [(0.057, 0), (0.061, 0.004)], coffee, 24)
    part.tube(
        [
            (x + 0.054 + 0.064 * math.sin(i * math.pi / 11), y, z + 0.098 + 0.039 * math.cos(i * math.pi / 11))
            for i in range(12)
        ],
        0.009,
        china,
        9,
    )
    part.tube([(x - 0.034, y - 0.086, z + 0.036), (x - 0.11, y - 0.121, z + 0.037)], 0.005, cutlery, 8)
    ellipsoid(part, (x - 0.033, y - 0.086, z + 0.037), (0.024, 0.014, 0.006), cutlery, 5, 10)


def redbird(export, palette):
    nickel = palette.plain("Brush nickel", (0.63, 0.664, 0.669), 0.226, 0.89)
    iron = palette.plain("Stove castings", (0.061, 0.047, 0.036), 0.46, 0.52)
    jade = palette.plain("Malted milk teal", (0.019, 0.226, 0.186), 0.32, 0.19)
    red = palette.plain("Cardinal red vitreous", (0.476, 0.015, 0.016), 0.265, 0.155)
    mustard = palette.plain("American mustard", (0.866, 0.51, 0.063), 0.42, 0.073)
    ceramic = palette.plain("Redbird china", (0.931, 0.813, 0.632), 0.284, 0.025)
    cream = palette.plain("Vanilla syrup", (0.822, 0.617, 0.328), 0.519)
    dark = palette.plain("Coffee bean", (0.043, 0.014, 0.004), 0.245)
    white = palette.plain("Pressed napkin", (0.88, 0.854, 0.766), 0.886)
    rim = palette.plain("Redbird ivory strip lamp", (0.95, 0.74, 0.441), 0.342, 0.06, (1.61, 1.18, 0.626))
    oak = material(palette, "Diner golden oak", "timber", 1.0, 126, size=512)
    tops = Part("Table settings, tabletop jukes, fresh pie and creamers", "room.redbird.place", 0.55)
    rng = random.Random(83201)

    def diner_set(x, y, z):
        for i, condiment in enumerate((mustard, red)):
            yy = y - 0.113 + i * 0.109
            tops.turned(
                (x, yy, z),
                [(0.034, 0), (0.047, 0.01), (0.047, 0.161), (0.037, 0.19), (0.028, 0.202)],
                condiment,
                16,
            )
            tops.turned(
                (x, yy, z + 0.204), [(0.032, 0), (0.029, 0.021), (0.009, 0.024), (0.005, 0.057)], white, 14
            )
            tops.turned((x, yy, z + 0.053), [(0.048, 0), (0.048, 0.063)], ceramic, 16)
        tops.box((x, y + 0.183, z + 0.096), (0.158, 0.184, 0.192), nickel)
        tops.box((x - 0.081, y + 0.183, z + 0.096), (0.012, 0.148, 0.135), white)
        for side in (-1, 1):
            tops.box((x + side * 0.082, y + 0.183, z + 0.093), (0.017, 0.117, 0.049), iron)
        tops.box((x - 0.009, y + 0.183, z + 0.201), (0.067, 0.126, 0.055), white)

    for i, y in enumerate((1.6, 4.10, 6.6)):
        diner_set(-3.957, y, 0.856)
        for side in (-1, 1):
            x = -3.481
            for line in range(5):
                tops.box(
                    (x + line * 0.026, y + side * 0.126, 0.851),
                    (0.020, 0.171, 0.002),
                    red if line % 2 else white,
                )
        # Rounded remote juke selector in the back corner of each booth.
        x = -4.625
        tops.box((x, y, 0.999), (0.26, 0.399, 0.30), nickel)
        tops.box((x + 0.129, y, 1.015), (0.03, 0.336, 0.224), jade)
        for row in range(6):
            for col in (-1, 1):
                tops.box(
                    (x + 0.151, y + col * 0.073, 0.962 + row * 0.024),
                    (0.014, 0.125, 0.015),
                    ceramic if row % 2 else cream,
                )
        for k in range(9):
            tops.box((x + 0.17, y - 0.144 + 0.036 * k, 0.932), (0.057, 0.023, 0.021), red if k % 2 else white)
        tops.tube([(x + 0.085, y - 0.169, 1.16), (x + 0.085, y + 0.169, 1.16)], 0.021, rim, 12)
    for i, y in enumerate((2.961, 4.537, 6.268)):
        diner_set(3.539, y, 1.119)
        tableware(tops, (2.861, y + 0.17, 1.123), ceramic, dark, nickel)
        for j in range(3):
            tops.turned(
                (3.535, y - 0.299, 1.117 + j * 0.013), [(0.097, 0), (0.124, 0.016), (0.122, 0.020)], ceramic, 20
            )
    for i in range(5):
        # Horizontal menu stands and a milk-glass straw dispenser.
        y = 1.94 + i * 1.03
        tops.box((2.744, y, 1.119), (0.293, 0.52, 0.004), red)
        tops.box((2.738, y, 1.122), (0.277, 0.508, 0.004), white)
        for line in range(7):
            tops.box((2.806 - 0.026 * line, y + 0.13, 1.126), (0.009, 0.122, 0.001), jade if line else red)
    tops.turned((3.57, 1.538, 1.118), [(0.071, 0), (0.084, 0.209), (0.073, 0.24)], red, 22)
    for j in range(21):
        angle = 2.4 * j
        x, y = math.sin(angle), math.cos(angle)
        tops.tube(
            [
                (3.57 + x * 0.05, 1.538 + y * 0.05, 1.345),
                (3.57 + x * 0.086, 1.538 + y * 0.086, 1.482 + rng.uniform(-0.036, 0.034)),
            ],
            0.005,
            white if j % 2 else red,
            7,
        )
    finish(tops, export, 0)
    bar = Part("Back bar | syrup rack, float taps and warming lamps", "room.redbird.bar", 1.18)
    for x in (4.63, -4.63):
        for z in (3.304, 3.423):
            bar.box((x * 1.083, 4, z), (0.228, 7.73, 0.105), jade if z < 3.4 else cream)
    for y in (0.4, 2.89, 5.32, 7.607):
        bar.box((0, y, 3.412), (10.31, 0.153, 0.128), ceramic)
        bar.box((0, y, 3.391), (10.35, 0.065, 0.113), nickel)
    for z in (1.975, 2.478, 2.976):
        bar.box((4.976, 4.132, z), (0.39, 6.01, 0.082), oak)
        bar.box((4.791, 4.132, z - 0.042), (0.077, 6.06, 0.051), jade)
        bar.box((4.839, 4.132, z - 0.077), (0.039, 5.98, 0.025), rim)
        for i in range(6):
            yy = 1.247 + 1.146 * i
            bar.tube([(4.773, yy, z - 0.005), (5.178, yy, z - 0.294)], 0.018, nickel, 7)
    for n in range(29):
        y = 1.286 + 0.198 * n
        x = 4.963
        for i, z in enumerate((2.019, 2.524)):
            if i and 12 <= n <= 18:
                continue
            m = [red, ceramic, cream, jade, dark, mustard][(n // 3 + i * 2) % 6]
            h = rng.uniform(0.201, 0.339)
            bar.turned(
                (x, y, z), [(0.054, 0), (0.069, 0.027), (0.069, h * 0.68), (0.037, h * 0.83), (0.029, h)], m, 12
            )
            bar.turned((x, y, z + h), [(0.034, 0), (0.034, 0.022)], nickel, 10)
            bar.turned((x, y, z + 0.048), [(0.071, 0), (0.071, h * 0.44)], white if n % 3 else red, 12)
    for i in range(5):
        y = 3.71 + 0.17 * i
        bar.turned((4.715, y, 1.0), [(0.072, 0), (0.046, 0.085), (0.041, 0.42), (0.065, 0.519)], nickel, 16)
        bar.tube([(4.701, y, 1.428), (4.431, y, 1.428), (4.401, y, 1.336)], 0.019, nickel, 10)
        bar.turned(
            (4.715, y, 1.517),
            [(0.033, 0), (0.056, 0.086), (0.047, 0.13)],
            (red, jade, cream, mustard, red)[i],
            16,
        )
    # Perforated metal and ceramic wall base; keep the path through the service door clear.
    for x, width in ((-1.885, 6.55), (4.12, 1.81)):
        for z, height, depth, mat in (
            (0.43, 0.84, 0.062, jade),
            (0.87, 0.091, 0.085, nickel),
            (0.12, 0.14, 0.081, iron),
        ):
            bar.box((x, 7.75, z), (width, depth, height), mat)
    finish(bar, export, 0.003)
    sign = lettering(
        export,
        "Fountain script",
        "room.redbird.ice-cream",
        "Soda Fountain",
        (4.731, 4.16, 2.729),
        0.263,
        1.55,
        rim,
        "Lobster-Regular",
        0.009,
    )
    sign.rotation_euler.z = -math.pi / 2


def orpheum(export, palette):
    brass = palette.plain("Orpheum spun brass", (0.611, 0.327, 0.079), 0.302, 0.797)
    dark = palette.plain("Lacquered walnut", (0.106, 0.032, 0.017), 0.367, 0.064)
    emerald = palette.plain("Orpheum lacquered green", (0.014, 0.082, 0.062), 0.36, 0.087)
    burgundy = material(palette, "Wine mohair carpet", "clay", 0.9, 207, (0.194, 0.019, 0.022), size=512)
    plush = palette.plain("Heavy theatre damask", (0.221, 0.016, 0.022), 0.86)
    light = palette.plain("Etched lamp shade", (0.966, 0.789, 0.56), 0.471, 0.02, (1.557, 0.874, 0.395))
    ink = palette.plain("Teller register", (0.024, 0.021, 0.017), 0.365, 0.416)
    cream = palette.plain("Admissions stub", (0.806, 0.634, 0.383), 0.77)
    p = Part("Box office | runners, pilasters and velvet swags", "room.orpheum.dado", 1.7)
    # The two carpet runners are parallel to the original accessible circulation routes.
    for side in (-1, 1):
        x = side * 2.145
        p.box((x, 4.433, 0.009), (1.964, 7.299, 0.015), burgundy)
        for offset in (-0.911, -0.839, 0.839, 0.911):
            p.box((x + offset, 4.435, 0.019), (0.022, 7.298, 0.003), brass)
        for j in range(13):
            z = 0.021
            y = 1.07 + j * 0.548
            for offset in (-0.692, 0.692):
                xx = x + offset
                p.tube(
                    [
                        (xx, y - 0.068, z),
                        (xx + 0.04, y, z),
                        (xx, y + 0.068, z),
                        (xx - 0.04, y, z),
                        (xx, y - 0.068, z),
                    ],
                    0.006,
                    cream,
                    6,
                )
        for edge in (-1, 1):
            dx = x + 0.778 * edge
            p.box((dx, 8.005, 1.24), (0.178, 0.248, 2.488), emerald)
            for shift in (-0.049, 0, 0.049):
                p.tube([(dx + shift, 7.868, 0.169), (dx + shift, 7.868, 2.382)], 0.013, brass, 8)
            for z in (0.09, 2.297, 2.406):
                p.box((dx, 7.953, z), (0.236, 0.34, 0.083), brass)
        p.box((x, 8.01, 2.586), (1.911, 0.268, 0.449), emerald)
        for j in range(15):
            dx = x + (j - 7) * 0.111
            h = 0.065 + 0.158 * (1 - (j - 7) ** 2 / 49)
            p.turned((dx, 7.848, 2.514 - h), [(0.024, 0), (0.058, 0.081), (0.074, h + 0.11)], plush, 10)
        lettering(
            export,
            "Auditorium entrance",
            "room.orpheum.hall." + str(side),
            "SCREEN  " + ("1" if side < 0 else "2"),
            (x, 7.843, 2.703),
            0.156,
            1.23,
            light,
            depth=0.008,
        )
        for y in (1.654, 3.774, 5.914, 7.631):
            p.box((side * 5.527, y, 2.102), (0.197, 0.263, 2.231), dark)
            p.box((side * 5.415, y, 2.005), (0.059, 0.167, 1.916), brass)
            for j in range(3):
                p.turned(
                    (side * 5.293, y + (j - 1) * 0.093, 1.71),
                    [(0.049, 0), (0.061, 0.05), (0.06, 0.526 + 0.095 * (j % 2))],
                    light,
                    12,
                )
            p.box((side * 5.281, y, 1.717), (0.269, 0.427, 0.126), brass)
        for z, mat in (
            (0.092, dark),
            (0.833, brass),
            (1.067, brass),
            (3.10, dark),
            (3.196, brass),
            (3.38, emerald),
        ):
            p.box((side * 5.526, 4.11, z), (0.161, 7.93, 0.041 if mat == brass else 0.148), mat)
        for y in (2.914, 4.859, 6.882):
            dx = side * 5.49
            p.box((dx, y, 2.064), (0.081, 1.219, 1.469), brass)
            poster = palette.print_ink("FoothillLimited" if y > 4 else "LongWayWest")
            xx = side * 5.442
            corners = [
                (xx, y - 0.559, 1.389),
                (xx, y + 0.559, 1.389),
                (xx, y + 0.559, 2.741),
                (xx, y - 0.559, 2.741),
            ]
            p.panel(corners[::-side], poster, [(0, 0), (1, 0), (1, 1), (0, 1)])
    for x, width in ((-4.23, 2.696), (0, 2.52), (4.23, 2.696)):
        p.box((x, 8.062, 0.503), (width, 0.135, 1.036), emerald)
        p.box((x, 7.979, 1.04), (width, 0.112, 0.064), brass)
        for j in range(11):
            p.box((x + (j - 5) * 0.22, 7.984, 0.499), (0.017, 0.022, 0.897), brass)
        if x != 0:
            p.box((x, 8.01, 1.996), (1.263, 0.142, 1.65), brass)
            p.box((x, 7.912, 1.996), (1.171, 0.086, 1.552), dark)
            p.panel(
                [
                    (x - 0.546, 7.856, 1.285),
                    (x + 0.546, 7.856, 1.285),
                    (x + 0.546, 7.856, 2.687),
                    (x - 0.546, 7.856, 2.687),
                ],
                palette.print_ink("LongWayWest"),
                [(0, 0), (1, 0), (1, 1), (0, 1)],
            )
    # Inset gilded fan echoing the crown on the street elevation.
    outline = [(-1.033, 1.713), (1.033, 1.713)]
    outline += [
        (1.033 * math.cos(n * math.pi / 48), 1.713 + 1.033 * math.sin(n * math.pi / 48)) for n in range(1, 48)
    ]
    p.emboss(outline, 7.972, 0.096, emerald)
    for j in range(25):
        a = math.pi * j / 24
        radius = 0.965 if j % 2 == 0 else 0.803
        p.tube(
            [
                (0.163 * math.cos(a), 7.931, 1.713 + 0.163 * math.sin(a)),
                (radius * math.cos(a), 7.931, 1.713 + radius * math.sin(a)),
            ],
            0.014,
            brass,
            9,
        )
    for r in (0.231, 0.988, 1.032):
        p.tube(
            [
                (r * math.cos(j * math.pi / 42), 7.924, 1.713 + r * math.sin(j * math.pi / 42))
                for j in range(43)
            ],
            0.018,
            brass,
            8,
        )
    p.box((0, 7.929, 1.681), (2.084, 0.057, 0.070), brass)
    lettering(
        export,
        "Orpheum inlaid fan",
        "room.orpheum.fan",
        "ORPHEUM",
        (0, 7.942, 1.351),
        0.249,
        1.886,
        brass,
        depth=0.018,
    )
    # The continuous brass proscenium follows the aisle overhead.
    for j in range(4):
        y = 2.8 + j * 1.34
        p.box((0, y, 3.338), (10.995, 0.133, 0.096), emerald)
        p.box((0, y, 3.279), (10.998, 0.065, 0.028), brass)
        p.turned((0, y, 3.113), [(0.049, 0), (0.292, 0.076), (0.367, 0.205)], light, 28)
        p.turned((0, y, 3.19), [(0.301, 0), (0.332, 0.021), (0.32, 0.049)], brass, 28)
    finish(p, export, 0)
    desk = Part("Ticket island | hand crank register and tickets", "room.orpheum.teller", 0.36)
    desk.box((-0.26, 1.29, 1.145), (0.49, 0.364, 0.142), dark)
    desk.box((-0.26, 1.37, 1.286), (0.426, 0.211, 0.211), ink)
    for i in range(5):
        desk.box((-0.406 + i * 0.073, 1.252, 1.31), (0.058, 0.025, 0.067), cream)
    for i in range(8):
        for j in range(3):
            desk.turned((-0.428 + i * 0.046, 1.101 + j * 0.044, 1.206), [(0.016, 0), (0.018, 0.036)], brass, 9)
    desk.turned(
        (0.417, 1.13, 1.076),
        [(0.081, 0), (0.091, 0.028), (0.089, 0.05), (0.061, 0.106), (0.031, 0.113)],
        brass,
        22,
    )
    desk.turned((0.417, 1.13, 1.189), [(0.018, 0), (0.019, 0.034), (0.026, 0.05)], ink, 14)
    for j in range(7):
        desk.box((0.24, 1.172 + j * 0.009, 1.077 + j * 0.007), (0.143, 0.085, 0.008), cream)
    finish(desk, export, 0.003)
