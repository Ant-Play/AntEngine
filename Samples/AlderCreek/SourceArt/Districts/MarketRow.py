"""The opposite side of Main Street, in the same survey space as PublicRealm."""

import math
import random
from dataclasses import dataclass

from DistrictGeometry import ellipsoid
from StreetSurfaces import material
from TownGeometry import Part, lettering


@dataclass(frozen=True)
class Frontage:
    name: str
    sign: str
    center: float
    width: float
    height: float
    depth: float
    bays: int
    paint: tuple
    trim: tuple
    accent: tuple
    canvas: tuple
    brick: bool = False


SHOPS = (
    Frontage(
        "bakery",
        "Marigold",
        -0.44,
        6.32,
        6.64,
        7.12,
        3,
        (0.84, 0.54, 0.25),
        (0.054, 0.192, 0.163),
        (0.87, 0.64, 0.30),
        (0.90, 0.75, 0.45),
    ),
    Frontage(
        "market",
        "VALLEY  MARKET",
        5.63,
        5.78,
        7.42,
        8.06,
        3,
        (0.64, 0.51, 0.35),
        (0.048, 0.106, 0.082),
        (0.17, 0.38, 0.21),
        (0.104, 0.29, 0.167),
        True,
    ),
    Frontage(
        "hotel",
        "CEDAR   HOUSE",
        25.06,
        7.32,
        9.57,
        8.40,
        4,
        (0.78, 0.72, 0.54),
        (0.034, 0.111, 0.146),
        (0.47, 0.21, 0.089),
        (0.48, 0.075, 0.036),
        True,
    ),
    Frontage(
        "barber",
        "BARBER  SHOP",
        31.50,
        5.5,
        5.86,
        6.68,
        3,
        (0.693, 0.745, 0.585),
        (0.10, 0.168, 0.184),
        (0.49, 0.077, 0.047),
        (0.20, 0.34, 0.41),
    ),
    Frontage(
        "books",
        "PAGE  &  PINE",
        -19.51,
        9.14,
        7.84,
        8.22,
        4,
        (0.46, 0.574, 0.53),
        (0.091, 0.155, 0.176),
        (0.64, 0.322, 0.07),
        (0.645, 0.272, 0.041),
    ),
)


def canopy(part, center, y, z, width, drop, reach, stripe, linen, supports, direction=-1):
    """Stitched, bowed duck canvas on iron stays. Each scallop spans a pair of stripes."""
    halves = 2 * round(width / 0.44)
    hem_y = y + direction * reach
    for j in range(halves):
        x0 = center - width * 0.5 + j * width / halves
        x1 = x0 + width / halves
        m = stripe if j % 2 == 0 else linen
        for k in range(5):

            def point(x, t):
                return x, y + direction * reach * t, z - drop * t - 0.058 * math.sin(math.pi * t)

            low, high = k / 5, (k + 1) / 5
            part.panel([point(x0, low), point(x0, high), point(x1, high), point(x1, low)], m)
        for k in range(4):
            a, b = x0 + (x1 - x0) * k / 4, x0 + (x1 - x0) * (k + 1) / 4

            def fringe(t):
                return z - drop - 0.105 - 0.065 * math.sin(math.pi * (j % 2 + t) / 2)

            part.panel(
                [
                    (a, hem_y, z - drop),
                    (a, hem_y, fringe(k / 4)),
                    (b, hem_y, fringe((k + 1) / 4)),
                    (b, hem_y, z - drop),
                ],
                m,
            )
    for x in (center - width * 0.5, center, center + width * 0.5):
        part.tube([(x, y, z - drop - 0.43), (x, hem_y - direction * 0.02, z - drop - 0.036)], 0.016, supports, 8)
        part.tube([(x, y, z - 0.033), (x, hem_y - direction * 0.02, z - drop - 0.036)], 0.012, supports, 8)
    part.tube(
        [
            (center - width * 0.5 - 0.03, hem_y, z - drop - 0.025),
            (center + width * 0.5 + 0.03, hem_y, z - drop - 0.025),
        ],
        0.023,
        supports,
        9,
    )


def finish(part, export, radius):
    obj = part.finish(export, bevel=radius)
    if radius:
        obj.modifiers["Edge catchlights"].segments = 2
    mod = obj.modifiers.new("Baked frame", "TRIANGULATE")
    mod.quad_method = "FIXED"


def flower_box(part, x, y, z, width, planter, greens, blossoms, rng):
    part.box((x, y, z), (width, 0.245, 0.18), planter)
    part.box((x, y, z + 0.082), (width + 0.035, 0.278, 0.042), planter)
    for j in range(23):
        cx = x + rng.uniform(-0.48, 0.48) * width
        cy = y + rng.uniform(-0.155, 0.113)
        level = z + 0.13 + rng.uniform(-0.045, 0.078)
        ellipsoid(part, (cx, cy, level), (0.102, 0.098, 0.096), rng.choice(greens), 3, 6, j * 53 + 7)
        if j % 3:
            ellipsoid(
                part,
                (cx, cy - 0.043, level + 0.074),
                (0.053, 0.048, 0.059),
                rng.choice(blossoms),
                3,
                6,
                j * 83 + 2,
            )


def bakery_display(stock, palette, center, z, tier, bay, white, copper):
    crust = palette.plain("Golden crust", (0.51, 0.171, 0.034), 0.72)
    sponge = palette.plain("Brioche", (0.78, 0.356, 0.081), 0.71)
    fruit = palette.plain("Cherry preserve", (0.55, 0.027, 0.008), 0.275)
    cocoa = palette.plain("Dark chocolate", (0.138, 0.042, 0.022), 0.418)
    if tier == 1:
        for i in (-1, 0, 1):
            x = center + i * 0.412
            stand = 0.094 if i else 0.155
            stock.turned(
                (x, 0.401, z - 0.034),
                [
                    (0.113, 0),
                    (0.09, 0.018),
                    (0.031, 0.033),
                    (0.027, stand - 0.029),
                    (0.173, stand - 0.012),
                    (0.175, stand + 0.005),
                ],
                copper,
                20,
            )
            top = z - 0.029 + stand
            filling = sponge if (bay + i) % 3 else cocoa
            for layer in range(2 if i else 3):
                stock.turned((x, 0.401, top), [(0.142, 0), (0.144, 0.042), (0.142, 0.052)], filling, 22)
                stock.turned((x, 0.401, top + 0.051), [(0.144, 0), (0.148, 0.011), (0.138, 0.024)], white, 22)
                top += 0.075
            for k in range(10):
                a = math.tau * k / 10
                ellipsoid(
                    stock,
                    (x + 0.108 * math.cos(a), 0.401 + 0.108 * math.sin(a), top + 0.012),
                    (0.024, 0.024, 0.022),
                    fruit,
                    4,
                    7,
                )
    else:
        for i in (-1, 0, 1):
            x = center + 0.435 * i
            stock.box((x, 0.39, z - 0.014), (0.409, 0.335, 0.036), copper)
            for j in range(3):
                yy = 0.29 + j * 0.103
                mat = crust if (i + j + bay) % 3 else sponge
                ellipsoid(stock, (x, yy, z + 0.039), (0.183, 0.049, 0.058), mat, 6, 14)
                for dx in (-0.093, -0.027, 0.043, 0.107):
                    stock.tube(
                        [
                            (x + dx - 0.02, yy - 0.024, z + 0.086 - 0.11 * abs(dx)),
                            (x + dx + 0.014, yy + 0.023, z + 0.09 - 0.11 * abs(dx)),
                        ],
                        0.007,
                        sponge,
                        6,
                    )


def build_shop(export, palette, shop, ordinal):
    rng = random.Random(1501 + ordinal)
    x, width, height, depth = shop.center, shop.width, shop.height, shop.depth
    left, right = x - width / 2, x + width / 2
    unit = width / shop.bays
    key = "street." + shop.name
    stone = material(palette, "Indiana limestone", "clay", 0.9, 207, (0.87, 0.79, 0.60), size=512)
    mortar = palette.plain("Warm shadow reveal", (0.134, 0.092, 0.060), 0.89)
    copper = palette.plain("Aged copper coping", (0.282, 0.137, 0.045), 0.4, 0.69)
    iron = palette.plain("Cast iron mullions", (0.025, 0.032, 0.029), 0.41, 0.47)
    white = palette.plain("Sign lettering glazeware", (0.98, 0.863, 0.588), 0.36, 0.08, (0.07, 0.045, 0.014))
    dark = palette.plain("Store recess", (0.014, 0.024, 0.022), 0.85)
    wood = material(palette, "Salvaged fir", "timber", 1.0, 126, size=512)
    cream = palette.plain("Unbleached sailcloth", (0.91, 0.805, 0.613), 0.87, double=True)
    metal = palette.plain("Weathered zinc downpipe", (0.191, 0.212, 0.225), 0.57, 0.78)
    fascia = palette.plain(shop.name + " painted millwork", shop.trim, 0.48, 0.12)
    accent = palette.plain(shop.name + " spandrel", shop.accent, 0.49, 0.07)
    canvas = palette.plain(shop.name + " striped duck", shop.canvas, 0.86, double=True)
    wall = (
        palette.surface("Rusticated brick", "brick", 311, 1024, virtual=True)
        if shop.brick
        else material(palette, shop.name + " limewash", "clay", 0.9, 207, shop.paint, size=512)
    )
    glass = palette.plain("Market display glazing", (0.39, 0.523, 0.46), 0.323, 0)
    glass.node_tree.nodes.get("Principled BSDF").inputs["Specular IOR Level"].default_value = 0.064
    glass["antThinGlass"] = True
    glass.node_tree.nodes.get("Principled BSDF").inputs["Alpha"].default_value = 0.105
    glass.diffuse_color = (0.39, 0.523, 0.46, 0.105)
    panes = [
        palette.plain("Sash reflection " + str(i), tint, 0.22, 0.33)
        for i, tint in enumerate(
            ((0.035, 0.076, 0.103), (0.065, 0.099, 0.117), (0.034, 0.052, 0.053), (0.120, 0.145, 0.145))
        )
    ]
    light = palette.plain("Amber milkglass", (0.83, 0.59, 0.274), 0.48, 0, (1.55, 0.77, 0.292))
    linen = palette.plain("Lamplight through linen", (0.312, 0.243, 0.177), 0.61, 0, (0.57, 0.268, 0.074))
    greens = [
        palette.plain("Window herbs " + str(i), tint, 0.84)
        for i, tint in enumerate(((0.08, 0.19, 0.042), (0.179, 0.295, 0.058), (0.045, 0.119, 0.041)))
    ]
    flowers = [
        palette.plain("Geranium " + str(i), tint, 0.88)
        for i, tint in enumerate(((0.746, 0.039, 0.032), (0.944, 0.176, 0.064), (0.983, 0.67, 0.441)))
    ]
    building = Part(shop.name + " | parapet, pilasters and window reveals", key + ".store", 2.3)
    trim = Part(shop.name + " | fanlights and recessed sashes", key + ".joinery", 1.17)
    shade = Part(shop.name + " | striped scalloped canopy", key + ".awning")
    shopfront = Part(shop.name + " | plate glass", key + ".glazing")
    stock = Part(shop.name + " | shop display and flowers", key + ".stock", 0.7)
    building.box((x, depth / 2 + 0.48, (height - 0.47) / 2), (width - 0.036, depth - 0.95, height + 0.13), wall)
    building.box((x, 0.84, 1.66), (width - 0.05, 0.34, 3.83), dark)
    building.box((x, 0.46, -0.086), (width - 0.018, 0.99, 0.206), stone)
    building.box((x, 0.90, (height + 3.05) * 0.5), (width - 0.018, 1.52, height - 3.05), wall)
    for side in (-1, 1):
        xx = x + side * (width * 0.5 - 0.139)
        building.box((xx, 0.474, (height - 0.26) / 2), (0.285, 0.99, height + 0.28), wall)
        for base, thick, extra in (
            (0.205, 0.41, 0.13),
            (0.49, 0.084, 0.092),
            (2.81, 0.11, 0.106),
            (3.68, 0.12, 0.13),
        ):
            building.box((xx, -0.046, base), (0.28 + extra, 0.24, thick), stone)
        for level in range(8):
            trim.box((xx, -0.067, 0.697 + level * 0.248), (0.19, 0.115, 0.229), stone)
    # The roof line is visible from the overlook as well as from the pavement.
    for z, extent, h, mat in (
        (3.13, 0.235, 0.13, accent),
        (3.80, 0.255, 0.13, stone),
        (height - 0.525, 0.295, 0.116, stone),
        (height - 0.20, 0.365, 0.17, stone),
        (height - 0.067, 0.423, 0.071, copper),
    ):
        building.box((x, 0.106, z), (width, extent, h), mat)
    # Upper side walls are exposed over the shorter adjacent storefronts.
    for side in (-1, 1):
        edge = x + side * width * 0.5
        if (shop.name in ("market", "barber") and side < 0) or (shop.name in ("bakery", "hotel") and side > 0):
            continue
        for row in range(2 if height > 9 else 1):
            sill = 4.018 + row * 2.438
            h = min(1.48, height - sill - 0.71)
            for j in range(3):
                yy = 1.57 + j * (depth - 3.17) / 2
                trim.box((edge, yy, sill + h * 0.5), (0.087, 1.294, h + 0.15), stone)
                trim.box((edge + 0.053 * side, yy, sill + h * 0.5), (0.053, 1.079, h), rng.choice(panes))
                for offset in (-0.259, 0.259):
                    trim.box((edge + 0.089 * side, yy + offset, sill + h * 0.5), (0.033, 0.033, h), fascia)
                trim.box((edge + 0.089 * side, yy, sill + h * 0.54), (0.047, 1.09, 0.044), stone)
                trim.box((edge + 0.043 * side, yy, sill), (0.366, 1.412, 0.105), stone)
        for h in (3.777, height - 0.185):
            trim.box((edge, depth / 2, h), (0.246, depth, 0.148), stone)
        for h in (1.17, 3.15, 5.98):
            if h < height:
                trim.box((edge + side * 0.084, depth - 0.522, h), (0.146, 0.225, 0.058), iron)
        trim.tube(
            [(edge + side * 0.074, depth - 0.522, 0.042), (edge + side * 0.074, depth - 0.522, height - 0.25)],
            0.058,
            copper,
            12,
        )
    for i in range(round(width / 0.247)):
        xx = left + 0.16 + i * 0.247
        trim.box((xx, 0.014, height - 0.347), (0.107, 0.24, 0.153), stone)
    for k in range(2):
        cx = x + (-1 if k == 0 else 1) * width * 0.247
        building.box((cx, depth * (0.38 + 0.26 * k), height - 0.11), (0.53, 0.58, 1.13), wall)
        building.box((cx, depth * (0.38 + 0.26 * k), height + 0.41), (0.614, 0.66, 0.145), stone)
        trim.turned(
            (cx, depth * (0.38 + 0.26 * k), height + 0.467),
            [(0.11, 0), (0.14, 0.236), (0.15, 0.283)],
            copper,
            10,
        )
    building.box((x, 0.03, 3.464), (width - 0.42, 0.25, 0.56), fascia)
    for z in (3.23, 3.69):
        trim.box((x, -0.107, z), (width - 0.51, 0.033, 0.031), copper)
    sign = lettering(
        export,
        shop.name + " | shop sign",
        key + ".sign",
        shop.sign,
        (x, -0.116, 3.467),
        0.408 if shop.name == "bakery" else 0.34,
        width - 0.90,
        white,
        "Lobster-Regular" if shop.name == "bakery" else "BebasNeue-Regular",
        0.016,
    )
    sign.data.bevel_resolution = 1
    for side in (-1, 1):
        for j in range(2):
            xx = x + side * width * (0.22 + 0.12 * j)
            trim.tube(
                [(xx, -0.055, 3.84), (xx, -0.32, 3.975), (xx, -0.49, 3.923), (xx, -0.49, 3.795)], 0.018, iron, 9
            )
            trim.turned(
                (xx, -0.49, 3.679), [(0.112, 0), (0.127, 0.021), (0.072, 0.077), (0.028, 0.125)], fascia, 16
            )
            trim.turned((xx, -0.49, 3.631), [(0.041, 0), (0.066, 0.024), (0.071, 0.061)], light, 12)
    floors = 2 if height > 9 else 1
    for bay in range(shop.bays):
        xx = left + (bay + 0.5) * unit
        for k in range(floors):
            bottom = 4.06 + k * 2.48
            top = min(bottom + 1.72, height - 0.772)
            ww = min(1.24, unit - 0.412)
            z = (top + bottom) / 2
            trim.box((xx, 0.119, z), (ww + 0.275, 0.102, top - bottom + 0.246), mortar)
            pane = rng.choice(panes)
            if (bay + k * 2 + ordinal) % 3 == 0:
                pane = linen
                for i in range(12):
                    u = (i - 5.5) / 12
                    if abs(u) > 0.27:
                        trim.box((xx + ww * u, 0.002, z), (ww * 0.053, 0.026, top - bottom), wood)
            trim.box((xx, 0.043, z), (ww, 0.071, top - bottom), pane)
            for side in (-1, 1):
                trim.box((xx + side * (ww * 0.5 + 0.039), 0.044, z), (0.112, 0.237, top - bottom + 0.142), stone)
                trim.box((xx + side * (ww * 0.5 - 0.026), -0.026, z), (0.045, 0.14, top - bottom - 0.012), fascia)
            trim.box((xx, -0.006, top + 0.062), (ww + 0.347, 0.31, 0.139), stone)
            trim.box((xx, -0.033, bottom - 0.01), (ww + 0.394, 0.397, 0.112), stone)
            trim.box((xx, -0.061, z), (0.045, 0.058, top - bottom - 0.064), stone)
            for loc in (z, top - 0.29):
                trim.box((xx, -0.067, loc), (ww, 0.073, 0.049), stone)
            for j in range(rng.randrange(1, 8)):
                trim.box(
                    (xx, -0.012, top - 0.058 - j * 0.078),
                    (ww - 0.11, 0.035, 0.056),
                    accent if ordinal == 0 else wood,
                )
            if shop.name in ("hotel", "bakery", "books") and bay % 2 == k % 2:
                flower_box(stock, xx, -0.216, bottom + 0.08, ww, fascia, greens, flowers, rng)
        # Bay mullions and the deep shadow behind the glass define an actual reveal.
        for side in (-1, 1):
            trim.box((xx + side * (unit * 0.5 - 0.086), 0.024, 1.51), (0.134, 0.21, 2.985), fascia)
        trim.box((xx, 0.037, 2.426), (unit - 0.108, 0.225, 0.088), fascia)
        trim.box((xx, 0.075, 2.72), (unit - 0.136, 0.063, 0.53), panes[1])
        for side in (-1, 0, 1):
            trim.box((xx + side * unit * 0.235, -0.02, 2.72), (0.027, 0.159, 0.511), copper)
        door = bay == (shop.bays // 2)
        low = 0.236 if door else 0.561
        trim.box((xx, 0.005, low * 0.493), (unit - 0.133, 0.15, low - 0.012), fascia)
        trim.box((xx, -0.074, low), (unit - 0.123, 0.175, 0.069), copper)
        for side in (-1, 1):
            trim.box(
                (xx + side * (unit * 0.5 - 0.183), 0.071, (low + 2.38) / 2), (0.058, 0.092, 2.38 - low), accent
            )
        if door:
            trim.box((xx, 0.002, 1.284), (0.108, 0.163, 2.161), fascia)
            if shop.name in ("bakery", "books", "market"):
                sign_x = xx + 0.412
                stock.box((sign_x, 0.097, 1.686), (0.496, 0.019, 0.244), fascia)
                stock.tube(
                    [(sign_x - 0.197, 0.090, 1.806), (sign_x, 0.09, 1.994), (sign_x + 0.197, 0.09, 1.806)],
                    0.005,
                    copper,
                    7,
                )
                for z in (1.582, 1.791):
                    stock.box((sign_x, 0.083, z), (0.456, 0.009, 0.008), copper)
                lettering(
                    export,
                    shop.name + " door notice",
                    key + ".notice",
                    "8 AM - 5 PM",
                    (sign_x, 0.08, 1.691),
                    0.109,
                    0.349,
                    white,
                    depth=0.002,
                )
            for side in (-1, 1):
                hx = xx + side * 0.116
                trim.tube(
                    [(hx, 0.017, 0.85), (hx, -0.116, 0.85), (hx, -0.116, 1.37), (hx, 0.017, 1.37)],
                    0.023,
                    copper,
                    9,
                )
        else:
            for offset in (-0.5, 0.5):
                trim.box((xx + offset * (unit - 0.393), 0.443, 1.47), (0.043, 0.428, 1.694), wood)
            trim.tube([(xx, 0.54, 2.117), (xx, 0.54, 2.436)], 0.011, copper, 8)
            for k in range(2):
                z = 0.86 + 0.59 * k
                stock.box((xx, 0.402, z - 0.062), (unit - 0.42, 0.41, 0.056), wood)
                stock.box((xx, 0.195, z - 0.078), (unit - 0.411, 0.017, 0.013), copper)
                if shop.name == "bakery":
                    bakery_display(stock, palette, xx, z, k, bay, white, copper)
                    continue
                for j in range(8):
                    cx = xx + (j - 3.5) * (unit - 0.524) / 8
                    h = rng.uniform(0.115, 0.317)
                    mat = rng.choice((copper, accent, white, wood, fascia))
                    if shop.name == "books":
                        stock.box((cx, 0.36, z + h * 0.5), (0.122, 0.172, h), mat)
                    elif shop.name == "hotel":
                        if j in (1, 6) and k == 0:
                            stock.turned(
                                (cx, 0.378, z),
                                [(0.118, 0), (0.029, 0.057), (0.023, 0.35), (0.103, 0.395)],
                                copper,
                                12,
                            )
                            stock.turned((cx, 0.378, z + 0.399), [(0.161, 0), (0.091, 0.203)], light, 16)
                    else:
                        stock.turned(
                            (cx, 0.33, z),
                            [(0.06, -0.04), (0.073, 0.03), (0.063, h * 0.64), (0.047, h * 0.72), (0.046, h)],
                            mat,
                            9,
                        )
                        stock.turned((cx, 0.33, z + h), [(0.049, 0), (0.043, 0.022)], white, 8)
                        stock.turned(
                            (cx, 0.33, z + 0.026),
                            [(0.074, 0), (0.074, h * 0.311)],
                            accent if j % 3 == 0 else white,
                            9,
                        )
            # Ribbed opal pendants, with a turned brass neck and both shade rings.
            fixtures = stock
            fixtures.turned(
                (xx, 0.54, 1.955),
                [
                    (0.079, 0),
                    (0.128, 0.011),
                    (0.157, 0.044),
                    (0.161, 0.08),
                    (0.146, 0.123),
                    (0.109, 0.154),
                    (0.065, 0.168),
                    (0.049, 0.202),
                ],
                light,
                56,
            )
            for z, r in ((0.014, 0.132), (0.065, 0.164), (0.119, 0.151), (0.169, 0.066)):
                fixtures.turned(
                    (xx, 0.54, 1.955 + z),
                    [(r - 0.01, 0), (r, 0.003), (r + 0.001, 0.008), (r - 0.01, 0.013)],
                    copper,
                    44,
                )
            fixtures.turned(
                (xx, 0.54, 2.123), [(0.056, 0), (0.054, 0.025), (0.028, 0.046), (0.021, 0.074)], iron, 28
            )
            if shop.name == "bakery":
                # Staggered glazed wall tiles behind the cake stands.
                for n in range(12):
                    for k in range(6):
                        dx = (k - 2.5) * 0.242 + 0.07 * (n % 2)
                        fixtures.box(
                            (xx + dx, 0.645, 0.675 + 0.131 * n),
                            (0.237, 0.033, 0.125),
                            fascia if (k + n * 2) % 7 else mortar,
                        )
                lettering(
                    export,
                    "Gilded shop window",
                    key + ".window." + str(bay),
                    "FRESH   BREAD" if bay == 0 else "PIES   &   CAKES",
                    (xx, 0.112, 0.704),
                    0.074,
                    1.073,
                    white,
                    depth=0.002,
                )
        x0, x1 = xx - unit * 0.5 + 0.103, xx + unit * 0.5 - 0.103
        shopfront.panel([(x0, 0.119, low), (x1, 0.119, low), (x1, 0.119, 2.4), (x0, 0.119, 2.4)], glass)
    canopy(shade, x, -0.12, 3.12, width - 0.61, 0.453, 1.02, canvas, cream, iron)
    pipe_x = right - 0.375
    trim.tube(
        [(pipe_x, 0.022, height - 0.54), (pipe_x, -0.087, height - 0.71), (pipe_x, -0.087, 3.86)],
        0.047,
        metal,
        10,
    )
    finish(building, export, 0.009)
    finish(trim, export, 0.006)
    finish(stock, export, 0)
    finish(shade, export, 0)
    finish(shopfront, export, 0)
