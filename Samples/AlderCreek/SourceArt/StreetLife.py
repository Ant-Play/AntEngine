"""Handmade storefront fixtures, product displays, gardens and exterior signage."""

import math
import random

from DistrictGeometry import ellipsoid
from MarketRow import canopy, finish
from StreetSurfaces import material
from TownGeometry import Part, lettering


def diner_sign(export, palette):
    jade = palette.plain("Redbird teal lacquer", (0.026, 0.225, 0.213), 0.325, 0.35)
    ruby = palette.plain("Redbird cherry enamel", (0.52, 0.038, 0.015), 0.32, 0.16)
    silver = palette.plain("Redbird polished trim", (0.653, 0.638, 0.564), 0.214, 0.88)
    ivory = palette.plain("Redbird warm ivory", (0.851, 0.738, 0.458), 0.382)
    tube = palette.plain("Redbird lit cream tube", (0.916, 0.761, 0.421), 0.36, 0.02, (2.47, 1.461, 0.587))
    amber = palette.plain("Redbird orange neon", (0.978, 0.228, 0.042), 0.48, 0, (2.8, 0.182, 0.032))
    graphite = palette.plain("Patinated bracket", (0.035, 0.052, 0.043), 0.46, 0.68)
    # The roof sign faces westbound arrivals across the diagonal of the intersection.
    sign = Part("Redbird | double return sign and starburst", "street.redbird.sign")
    x, y = 18.229, -0.46
    for support in (-0.42, 0.42):
        sign.tube([(x + support, y, 3.46), (x + support, y, 6.7)], 0.064, graphite, 14)
        sign.tube([(x + support, 1.33, 3.77), (x + support, y, 5.103)], 0.042, graphite, 12)
        sign.box((x + support, 0.46, 3.793), (0.192, 2.13, 0.132), graphite)
    sign.emboss(
        [
            (x - 0.536, 3.094),
            (x + 0.536, 3.094),
            (x + 0.651, 6.72),
            (x + 0.523, 6.881),
            (x - 0.523, 6.881),
            (x - 0.651, 6.72),
        ],
        y - 0.085,
        0.214,
        jade,
    )
    sign.emboss(
        [
            (x - 0.433, 3.205),
            (x + 0.433, 3.205),
            (x + 0.544, 6.61),
            (x + 0.469, 6.729),
            (x - 0.469, 6.729),
            (x - 0.544, 6.61),
        ],
        y - 0.116,
        0.04,
        ruby,
    )
    for side in (-1, 1):
        sign.tube(
            [
                (x + 0.499 * side, y - 0.136, 3.168),
                (x + 0.601 * side, y - 0.136, 6.698),
                (x + 0.497 * side, y - 0.136, 6.797),
                (x, y - 0.136, 6.797),
            ],
            0.022,
            silver,
            10,
        )
        for j in range(19):
            z = 3.25 + j * 0.18
            ellipsoid(sign, (x + side * (0.469 + j * 0.0056), y - 0.137, z), (0.024, 0.028, 0.029), tube, 4, 8)
    for i, letter in enumerate("DINER"):
        z = 6.311 - i * 0.651
        lettering(
            export,
            "Enamel letter " + letter,
            "street.redbird.letter." + str(i),
            letter,
            (x, y - 0.197, z),
            0.523,
            0.588,
            tube,
            depth=0.028,
        )
    for a in range(8):
        angle = a * math.pi / 4
        length = (0.497 if a % 2 else 0.725) if a % 4 else 0.935

        def star(t):
            return (x + math.cos(angle) * t, y - 0.297, 7.019 + math.sin(angle) * t)

        sign.tube([star(0.10), star(length)], 0.019, amber, 9)
    ellipsoid(sign, (x, y - 0.281, 7.019), (0.197, 0.074, 0.197), ivory, 9, 24)
    finish(sign, export, 0.006)

    cornice = Part("Redbird | architectural neon and curved sun fins", "street.redbird.eaves")
    for sx in (-1, 1):
        center = 14 + sx * 3.04
        for zz, mat in ((2.502, amber), (3.407, tube)):
            cornice.tube([(center - 2.363, -0.371, zz), (center + 2.363, -0.371, zz)], 0.013, mat, 8)
        for j in range(18):
            xx = center + (j - 8.5) * 0.254
            cornice.tube([(xx, -0.374, 2.463), (xx, -0.12, 2.463)], 0.012, graphite, 6)
        for h, d in ((2.512, 0.815), (2.586, 0.681)):
            cornice.box((center, -d * 0.50, h), (4.648, d, 0.038), ivory if h > 2.54 else jade)
        cornice.tube([(center - 2.323, -0.811, 2.512), (center + 2.323, -0.811, 2.512)], 0.019, silver, 10)
        for xx in (center - 2.21, center, center + 2.21):
            cornice.tube([(xx, -0.75, 2.523), (xx, -0.112, 3.166)], 0.021, silver, 8)
    for i in range(3):
        cornice.box((18.92, 4.24 + i, 3.995), (0.74, 0.725, 0.561), graphite)
        cornice.turned(
            (18.92, 4.24 + i, 4.232), [(0.197, 0), (0.249, 0.16), (0.286, 0.261), (0.286, 0.319)], silver, 18
        )
    finish(cornice, export, 0.006)


def frontage(export, palette, walls):
    pine = palette.plain("Cypress ironwork", (0.029, 0.124, 0.101), 0.459, 0.13)
    ochre = palette.plain("Hand-painted gilt", (0.78, 0.537, 0.178), 0.446, 0.415)
    linen = palette.plain("Oatmeal canvas", (0.849, 0.732, 0.485), 0.98, double=True)
    stripe = palette.plain("Coach green duck", (0.032, 0.154, 0.124), 0.95, double=True)
    red = palette.plain("Awning claret", (0.388, 0.026, 0.016), 0.91, double=True)
    indigo = palette.plain("Ship blue cotton", (0.048, 0.135, 0.216), 0.90, double=True)
    iron = palette.plain("Awning brackets", (0.061, 0.063, 0.052), 0.56, 0.66)
    wood = material(palette, "Salvaged fir", "timber", 1.0, 126, size=512)
    shades = Part("Ribbed fabric and folding window stays", "street.south.awnings", 0.8)
    for x, width, m in [(-19.15, 6.80, red), (-10.85, 8.253, stripe), (19.35, 7.56, indigo)]:
        for side in (-1, 1):
            canopy(
                shades,
                x + side * (width * 0.266),
                -12.285,
                2.735,
                width * 0.434,
                0.298,
                0.992,
                m,
                linen,
                iron,
                1,
            )
    # The printworks front and its fluted recessed glazing.
    for x in (-13.11, -8.868):
        canopy(shades, x, -0.198, 3.453, 2.967, 0.531, 0.873, stripe, linen, iron)
    finish(shades, export, 0)
    fruit = [
        palette.plain("Market " + label, color, 0.58)
        for label, color in [
            ("Gala", (0.657, 0.054, 0.018)),
            ("peaches", (0.95, 0.284, 0.047)),
            ("Granny Smith", (0.329, 0.544, 0.035)),
            ("lemons", (0.965, 0.607, 0.017)),
            ("Bartlett", (0.629, 0.69, 0.078)),
            ("plums", (0.234, 0.032, 0.084)),
        ]
    ]
    stand = Part("Market | orchard boxes, handcart wheels and stall", "street.market.stall", 0.7)
    produce = Part("Market | fresh orchard produce", "street.market.produce", 0.7)
    rng = random.Random(117)
    for column, x in enumerate((3.418, 4.202, 6.886, 7.654)):
        y = -0.322
        walls.append(((x, y, 0.46), (0.757, 0.622, 0.91)))
        stand.box((x, y, 0.451), (0.695, 0.53, 0.822), wood)
        for z in (0.14, 0.376, 0.59, 0.78):
            stand.box((x, y - 0.293, z), (0.731, 0.053, 0.13), wood)
        for side in (-1, 1):
            stand.box((x + 0.33 * side, y - 0.326, 0.438), (0.056, 0.043, 0.837), pine)
            stand.box((x + 0.345 * side, y, 0.866), (0.034, 0.63, 0.15), wood)
        stand.box((x, y - 0.331, 0.716), (0.232, 0.014, 0.113), linen)
        for i in range(6):
            for j in range(5):
                r = rng.uniform(0.048, 0.062)
                at = (
                    x + (i - 2.5) * 0.108 + rng.uniform(-0.016, 0.016),
                    y + (j - 2) * 0.101,
                    0.879 + rng.uniform(0.01, 0.061),
                )
                ellipsoid(produce, at, (r, r, r * 1.11), fruit[(column + int(i > 3)) % len(fruit)], 6, 11)
                if i % 2 == 0:
                    produce.tube(
                        [(at[0], at[1], at[2] + r), (at[0] + 0.008, at[1], at[2] + r + 0.021)], 0.0034, wood, 5
                    )
    finish(stand, export, 0.002)
    # Already smooth fruit should not receive a bevel on every edge of the wooden bins.
    finish(produce, export, 0)
    sign = Part("Sidewalk | standing menu and chalk rails", "street.menu", 0.65)
    for x, y in ((-0.991, -0.419), (15.41, -0.488)):
        walls.append(((x, y, 0.559), (0.599, 0.423, 1.13)))
        sign.box((x, y, 0.648), (0.588, 0.074, 0.819), pine)
        for side in (-1, 1):
            sign.tube(
                [
                    (x + side * 0.283, y - 0.239, 0.031),
                    (x + side * 0.283, y, 1.16),
                    (x + side * 0.283, y + 0.23, 0.031),
                ],
                0.027,
                wood,
                8,
            )
        for z in (0.24, 1.058):
            sign.box((x, y - 0.05, z), (0.646, 0.073, 0.064), wood)
        for i, width in enumerate((0.27, 0.32, 0.25, 0.36, 0.24)):
            sign.box((x - 0.04, y - 0.047, 0.715 - 0.086 * i), (width, 0.013, 0.009), linen)
            sign.box((x + 0.197, y - 0.047, 0.715 - 0.086 * i), (0.046, 0.013, 0.014), ochre)
        lettering(
            export,
            "Daily chalk special",
            "street.menu.heading." + str(int(x)),
            "TODAY" if x < 0 else "PIE & JOE",
            (x, y - 0.056, 0.883),
            0.131,
            0.438,
            linen,
            depth=0.004,
        )
    finish(sign, export, 0.004)

    # Put visual weight at street level as well as on the upper storefronts.
    cast = Part("Stamped drain covers, curb boxes and parking paint", "street.pavement.detail")
    for x, y, z in [
        (-1.96, -6.023, -0.111),
        (11.04, -5.81, -0.111),
        (22.43, -6.31, -0.111),
        (-14.6, -6.092, -0.111),
    ]:
        zz = z - (y + 6.5) * 0.012
        cast.turned((x, y, zz), [(0.367, -0.021), (0.373, 0.011), (0.334, 0.016)], iron, 36)
        cast.turned((x, y, zz + 0.016), [(0.302, 0), (0.301, 0.003)], pine, 32)
        for k in range(-6, 7):
            h = math.sqrt(0.289**2 - (0.043 * k) ** 2)
            cast.box((x + k * 0.043, y, zz + 0.022), (0.017, 2 * h, 0.008), iron)
    for x in (-23.74, -17.42, -9.06, -2.48, 3.4, 11.16, 16.86, 22.67, 25.8, 31.5):
        for side, y in ((-1, -8.74), (1, -4.15)):
            z = -0.139 if side < 0 else -0.145
            cast.box((x, y, z + 0.017), (0.058, 0.77, 0.007), linen)
            cast.box((x, y - 0.339 * side, z + 0.018), (0.382, 0.062, 0.009), linen)
    for x, y in [(-1.43, -2.47), (17.47, -10.45)]:
        walls.append(((x, y, 0.491), (0.559, 0.455, 0.98)))
        cast.box((x, y, 0.381), (0.489, 0.391, 0.721), iron)
        cast.box((x, y, 0.817), (0.603, 0.471, 0.625), red)
        cast.box((x, y, 1.137), (0.633, 0.513, 0.057), pine)
        for side in (-1, 1):
            cast.box((x, y + side * 0.237, 0.887), (0.528, 0.028, 0.385), iron)
            cast.box((x, y + side * 0.255, 0.927), (0.426, 0.017, 0.206), linen)
            for row in range(4):
                cast.box((x, y + side * 0.271, 0.978 - 0.033 * row), (0.30 + 0.02 * row, 0.016, 0.013), pine)
            cast.tube(
                [
                    (x - 0.16, y + side * 0.262, 0.677),
                    (x - 0.16, y + side * 0.288, 0.689),
                    (x + 0.16, y + side * 0.288, 0.689),
                    (x + 0.16, y + side * 0.262, 0.677),
                ],
                0.017,
                ochre,
                8,
            )
    finish(cast, export, 0)
    back = Part("Redbird | service hatch, conduit and diner livery", "street.delivery")
    back.box((12.3, 8.064, 1.85), (4.84, 0.148, 2.491), pine)
    for z in (0.698, 3.008):
        back.box((12.3, 8.159, z), (4.712, 0.024, 0.043), ochre)
    for words, z, h, w, font in [
        ("Redbird", 2.31, 0.89, 3.74, "Lobster-Regular"),
        ("HOME  MADE  PIES", 1.49, 0.248, 3.51, "BebasNeue-Regular"),
        ("DELIVERIES   6 - 9  AM", 0.99, 0.131, 3.1, "BebasNeue-Regular"),
    ]:
        text = lettering(
            export,
            "Wall lettering " + words,
            "street.delivery." + str(z),
            words,
            (12.3, 8.173, z),
            h,
            w,
            linen,
            font,
            0.008,
        )
        text.rotation_euler.z = math.pi
    for x in (9.174, 18.912):
        back.tube([(x, 8.145, 0.07), (x, 8.145, 2.929), (x, 8.174, 3.38), (x, 7.906, 3.687)], 0.066, iron, 12)
        for z in (0.61, 1.99, 3.219):
            back.box((x, 8.11, z), (0.181, 0.171, 0.037), ochre)
    for side in (-1, 1):
        xx = 16.31 + side * 0.928
        back.box((xx, 8.103, 2.424), (0.138, 0.079, 0.213), pine)
        back.tube([(xx, 8.129, 2.416), (xx, 8.833, 2.64)], 0.023, iron, 7)
    back.box((16.31, 8.4, 2.65), (2.624, 0.948, 0.11), pine)
    finish(back, export, 0.008)


def planted_edges(export, palette):
    """Flowers and trailing leaves on the five existing cedar planters."""
    rng = random.Random(22796)
    greens = [
        palette.plain("Plant foliage " + str(i), c, 0.815, double=True)
        for i, c in enumerate(
            ((0.022, 0.082, 0.021), (0.036, 0.156, 0.029), (0.162, 0.318, 0.034), (0.366, 0.438, 0.07))
        )
    ]
    blooms = [
        palette.plain("Flower petals " + str(i), c, 0.73, double=True)
        for i, c in enumerate(
            (
                (0.915, 0.101, 0.028),
                (0.922, 0.429, 0.053),
                (0.925, 0.77, 0.455),
                (0.582, 0.053, 0.131),
                (0.341, 0.141, 0.416),
            )
        )
    ]
    pollen = palette.plain("Gold pollen", (0.917, 0.473, 0.025), 0.867)
    for i, (x, y, width, z) in enumerate(
        (
            (-6.54, -0.61, 1.35, 0.475),
            (6.46, -0.68, 1.36, 0.475),
            (10.1, -0.38, 1.64, 0.475),
            (-7.29, -11.08, 1.36, 0.475),
            (18.9, -2.32, 1.35, 0.475),
        )
    ):
        bunch = Part("Planted trough " + str(i + 1), f"street.garden.{i}", 0.45)
        for j in range(int(45 * width)):
            xx = x + rng.uniform(-0.47, 0.47) * width
            yy = y + rng.uniform(-0.207, 0.207)
            length = rng.uniform(0.128, 0.33)
            tilt = rng.random() * math.tau

            def point(t, w):
                span = length * t * 0.861
                return (
                    xx + span * math.cos(tilt) + w * math.sin(tilt),
                    yy + span * math.sin(tilt) - w * math.cos(tilt),
                    z + length * math.sin(t * 2.52),
                )

            leaf = rng.choice(greens)
            for h, k in ((0, 0.4), (0.4, 0.7), (0.7, 1.0)):
                broad = 0.054 * math.sin(0.14 + h * 2.93)
                tip = 0.054 * math.sin(0.14 + k * 2.93)
                bunch.panel([point(h, -broad), point(h, broad), point(k, tip), point(k, -tip)], leaf)
            if j % 2 == 0:
                tx, ty = xx + 0.073 * math.cos(tilt), yy + 0.058 * math.sin(tilt)
                top = z + rng.uniform(0.215, 0.486)
                bunch.tube([(xx, yy, z), (tx, ty, top)], 0.0046, greens[1], 4)
                shade = blooms[rng.choice([i % 4, 1, (i + 2) % 5])]
                phase = rng.random() * 3.71
                for k in range(7):
                    t = math.tau * k / 7 + phase

                    def petal(a, r, rise):
                        return tx + r * math.cos(a), ty + r * math.sin(a), top + rise - 0.029 * math.sin(a)

                    bunch.panel(
                        [
                            (tx, ty, top),
                            petal(t - 0.465, 0.05, 0.006),
                            petal(t, 0.071, 0.021),
                            petal(t + 0.465, 0.05, 0.008),
                        ],
                        shade,
                    )
                ellipsoid(bunch, (tx, ty, top + 0.008), (0.022, 0.022, 0.018), pollen, 3, 6)
        finish(bunch, export, 0)
