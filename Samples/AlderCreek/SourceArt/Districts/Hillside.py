"""Independent residential source assets and continuous climb to an accessible roof deck."""

from dataclasses import dataclass
import math
import random

from DistrictGeometry import alder, collection, ellipsoid, flat, flowering_planter, rail, ribbon, slab
from TownGeometry import Part, lettering


ROUTE_WIDTH = 3.2
ROUTE = [
    ("Alder Walk lower ramp", (0, 0, .06), (0, 8.0, 1.18)),
    ("Alder Walk first turn", (0, 8.0, 1.18), (0, 9.6, 1.18)),
    ("Alder Walk first landing crossing", (0, 9.6, 1.18), (1.6, 9.6, 1.18)),
    ("Madrone Terrace ramp", (1.6, 9.6, 1.18), (7.8, 9.6, 2.17)),
    ("Madrone Terrace second turn", (7.8, 9.6, 2.17), (9.4, 9.6, 2.17)),
    ("Madrone Terrace second landing crossing", (9.4, 9.6, 2.17), (9.4, 11.2, 2.17)),
    ("Lookout mid slope", (9.4, 11.2, 2.17), (9.4, 19.2, 3.37)),
    ("Lookout terrace", (9.4, 19.2, 3.37), (9.4, 22.4, 3.37)),
    ("Lookout upper slope", (9.4, 22.4, 3.37), (9.4, 30.1, 4.60)),
    ("Lookout roof landing", (9.4, 30.1, 4.60), (9.4, 32.2, 4.60)),
]


@dataclass(frozen=True)
class Home:
    key: str
    title: str
    address: str
    at: tuple
    width: float
    length: float
    wall: float
    rise: float
    siding: tuple
    accent: tuple
    roof: tuple
    style: str


HOMES = [
    Home("fern", "Fern Craftsman", "21", (-5.64, 2.55, .32), 6.65, 5.65, 2.69, .90,
         (.226, .331, .255), (.188, .254, .208), (.109, .138, .144), "craftsman"),
    Home("lark", "Lark Bungalow", "24", (5.73, 1.18, .43), 6.06, 4.87, 2.61, 1.18,
         (.406, .570, .595), (.218, .371, .415), (.193, .171, .146), "bungalow"),
    Home("copper", "Copper Cottage", "32", (-6.20, 16.35, 1.58), 6.30, 6.52, 2.83, 1.55,
         (.535, .347, .284), (.347, .199, .169), (.173, .181, .154), "cottage"),
    Home("lookout", "Lookout House", "40", (9.40, 30.10, 1.88), 6.05, 7.2, 2.72, 1.22,
         (.650, .550, .366), (.295, .328, .217), (.119, .153, .118), "lookout"),
]


def box_on_face(part, origin, axis, inside, along, depth, z, width, thickness, height, material):
    x = origin[0] + axis[0] * along + inside[0] * depth
    y = origin[1] + axis[1] * along + inside[1] * depth
    size = (width, thickness, height) if axis[0] else (thickness, width, height)
    part.box((x, y, origin[2] + z), size, material)


def facade(parts, mats, origin, axis, inside, width, height, openings):
    wall, frames, insert = parts
    siding, siding_deep, trim, accent, glazing_a, glazing_b, shadow, brass = mats
    def box(part, along, depth, z, size, material):
        box_on_face(part, origin, axis, inside, along, depth, z, *size, material)

    # Horizontal laps end at actual openings. The windows sit behind the cladding plane.
    y_breaks = sorted({0, height, *(min(height, i * .167) for i in range(1, math.ceil(height / .167))),
                       *(value for _, _, bottom, top, _ in openings for value in (bottom, top))})
    for low, high in zip(y_breaks, y_breaks[1:]):
        blocked = sorted((left, right) for left, right, bottom, top, _ in openings
                         if bottom < (low + high) * .5 < top)
        free = [(-width * .5, blocked[0][0])] if blocked else [(-width * .5, width * .5)]
        if blocked:
            free.extend((first[1], second[0]) for first, second in zip(blocked, blocked[1:]))
            free.append((blocked[-1][1], width * .5))
        stripe = math.floor((low + .003) / .167)
        for left, right in free:
            if right - left < .02:
                continue
            box(wall, (left + right) * .5, .075, (low + high) * .5, (right - left, .15, high - low),
                siding_deep if stripe % 7 == 2 else siding)
            if high - low > .04:
                box(wall, (left + right) * .5, -.003, low + .021, (right - left - .006, .040, .035), siding_deep)
    box(frames, 0, -.025, .17, (width, .10, .15), accent)
    for edge in (-1, 1):
        box(frames, edge * (width * .5 - .064), -.03, height * .5, (.121, .12, height), trim)
    for left, right, bottom, top, kind in openings:
        center, mid = (left + right) * .5, (bottom + top) * .5
        open_width, open_height = right - left, top - bottom
        jamb = .066 if kind == "door" else .054
        for x in (left, right):
            box(frames, x, .035, mid, (jamb, .238, open_height + .082), trim)
        for z in (bottom, top):
            box(frames, center, .041, z, (open_width + .12, .23, .07), trim)
        box(insert, center, .138, mid, (open_width - .065, .026, open_height - .055), shadow)
        if kind == "door":
            box(insert, center, .128, mid, (open_width - .116, .039, open_height - .087), accent)
            for offset in (-.23, .18):
                box(frames, center, .100, bottom + open_height * (.47 + offset),
                    (open_width * .58, .029, .39), siding_deep)
            box(frames, center, .089, top - .39, (open_width * .63, .027, .48), trim)
            box(insert, center, .069, top - .39, (open_width * .51, .012, .38), glazing_a)
            box(frames, right - .27, .063, bottom + .94, (.113, .085, .035), brass)
            box(frames, center, -.029, bottom + .022, (open_width + .10, .32, .044), accent)
        else:
            for side, pane in [(-1, glazing_a), (1, glazing_b)]:
                box(insert, center + side * open_width * .244, .109, mid,
                    (open_width * .455, .019, open_height - .10), pane)
            box(frames, center, .078, mid, (.041, .065, open_height - .03), trim)
            if kind == "mullioned":
                box(frames, center, .075, mid, (open_width * .92, .061, .044), trim)
            box(frames, center, -.079, bottom - .035, (open_width + .168, .264, .060), accent)
            box(frames, center, -.023, top + .042, (open_width + .198, .145, .06), trim)


def gable(parts, at, width, y0, y1, z, rise, materials, pitch_axis="x"):
    roof, boards = parts
    tile, lighter, darker, trim = materials
    x, y, base = at
    y0, y1, z = y + y0, y + y1, base + z
    side = width / 2 + .28
    height = z + rise
    if pitch_axis == "y":
        # Hipped street-facing variant uses a lower full-length gable with an accent ridge.
        side *= .96
    slab(roof, [(x - side, y0, z), (x, y0, height), (x, y1, height), (x - side, y1, z)], .142, tile, darker)
    slab(roof, [(x, y0, height), (x + side, y0, z), (x + side, y1, z), (x, y1, height)], .142, tile, darker)
    for side_sign in (-1, 1):
        for i in range(12):
            inner, outer = i * side / 12, (i + .86) * side / 12
            a, b = sorted([side_sign * inner, side_sign * outer])
            za, zb = height - abs(a) / side * rise + .012, height - abs(b) / side * rise + .012
            row = darker if i % 4 == 0 else lighter if i % 3 == 0 else tile
            slab(roof, [(x + a, y0 + .015, za), (x + b, y0 + .015, zb), (x + b, y1 - .015, zb),
                        (x + a, y1 - .015, za)], .013, row, tile)
        eave_x = x + side_sign * side
        boards.box((eave_x, (y0 + y1) * .5, z - .076), (.092, y1 - y0 + .11, .18), trim)
        for setback in (y0, y1):
            boards.tube([(eave_x, setback, z - .048), (x, setback, height - .025)], .061, trim, 7)
    for edge_y, orientation in ((y0 + .27, -1), (y1 - .25, 1)):
        corners = [(x - width * .5, edge_y, z - .17), (x + width * .5, edge_y, z - .17), (x, edge_y, height - .12)]
        roof.panel(corners if orientation < 0 else list(reversed(corners)), lighter)
    boards.tube([(x, y0 - .055, height + .016), (x, y1 + .055, height + .016)], .047, darker, 9)


def build_house(root, palette, spec):
    x, y, z = spec.at
    width, length, height = spec.width, spec.length, spec.wall
    export = collection(root, spec.title, spec.at)
    key = "district.homes." + spec.key
    material = lambda label, color, rough=.70, metal=0, emission=None: palette.plain(
        spec.title + " " + label, color, rough, metal, emission)
    siding = material("painted clapboard", spec.siding, .76)
    deep = material("weather in the lap", tuple(c * .84 for c in spec.siding), .81)
    trim = material("warm ivory joinery", (.730, .675, .535), .65)
    accent = material("door and sash accent", spec.accent, .55)
    glass_a = material("blue gray reflected glass", (.185, .240, .266), .28, .24)
    glass_b = material("dark glass and curtain", (.094, .126, .143), .32, .19)
    shadow = material("unlit window pocket", (.037, .052, .054), .58)
    brass = material("brass latch and plate", (.264, .166, .054), .38, .74)
    foot = material("split footing stone", (.398, .378, .321), .9)
    wood = material("oiled deck boards", (.292, .195, .118), .76)
    wood_dark = material("weathered deck endgrain", (.215, .136, .083), .8)
    roof = material("stone asphalt shingle", spec.roof, .87)
    lighter = material("lighter shingle course", tuple(c * 1.16 for c in spec.roof), .91)
    darker = material("dark shingle felt", tuple(c * .78 for c in spec.roof), .93)
    mats = siding, deep, trim, accent, glass_a, glass_b, shadow, brass

    foundation = Part("Floor slab and narrow stem walls", key + ".foundation", 1.64)
    flat(foundation, x - width * .5, x + width * .5, y, y + length, z + .014, .50, wood, foot)
    for edge in (-1, 1):
        for i in range(10):
            foundation.box((x + edge * (width * .5 - .04), y + (i + .5) * length / 10, z - .282),
                           (.20, length / 10 - .029, .31), foot)
        for yy in (y - .022, y + length + .022):
            foundation.box((x + edge * (width * .5 - .135), yy, z - .286), (.36, .14, .33), foot)
    foundation.finish(export, bevel=.016)
    wall = Part("Four cut-out elevations with individual siding laps", key + ".siding", 1.64)
    frames = Part("Recessed casing, sills, doors, and trims", key + ".trim", .8)
    windows = Part("Glass and raised door panels", key + ".insets", .75)
    front_panes = [(-2.55, -1.39, .81, 2.15, "mullioned"),
                  (-.56, .56, 0, 2.18, "door"), (1.29, 2.46, .81, 2.15, "mullioned")]
    if spec.style == "bungalow":
        front_panes = [(-2.48, -.89, .91, 2.06, "mullioned"),
                       (-.54, .58, 0, 2.15, "door"), (1.19, 2.35, .87, 2.03, "mullioned")]
    if spec.style == "cottage":
        front_panes = [(-2.31, -1.19, .83, 2.28, "mullioned"),
                       (-.54, .61, 0, 2.26, "door"), (1.37, 2.48, .58, 2.32, "window")]
    back_panes = [(-2.18, -1.13, .89, 2.18, "mullioned"), (-.52, .55, 0, 2.18, "door"),
                  (1.35, 2.26, 1.05, 2.12, "window")]
    facade((wall, frames, windows), mats, (x, y, z), (1, 0), (0, 1), width, height, front_panes)
    facade((wall, frames, windows), mats, (x, y + length, z), (-1, 0), (0, -1), width, height, back_panes)
    for side in (-1, 1):
        panes = [(-length * .4, -length * .2, .88, 2.04, "mullioned"),
                 (length * .13, length * .36, .78, 2.13, "mullioned" if side < 0 else "window")]
        if spec.style == "lookout":
            panes.append((-.33, .41, 1.43, 2.23, "window"))
        facade((wall, frames, windows), mats, (x + side * width * .5, y + length * .5, z),
               (0, side), (-side, 0), length, height, panes)
    wall.finish(export, bevel=.004).modifiers["Edge catchlights"].segments = 1
    frames.finish(export, bevel=.012).modifiers["Edge catchlights"].segments = 2
    windows.finish(export, bevel=.005).modifiers["Edge catchlights"].segments = 1

    main_roof = Part("Layered shingle roofs and cap", key + ".roof", 1.9)
    eaves = Part("Roof fascia, rafter tails, and rainwater", key + ".eaves", .9)
    if spec.style == "lookout":
        gable((main_roof, eaves), spec.at, width, 3.88, length + .30, height, spec.rise,
              (roof, lighter, darker, trim))
    else:
        gable((main_roof, eaves), spec.at, width, -.31, length + .29, height, spec.rise,
              (roof, lighter, darker, trim), "y" if spec.style == "bungalow" else "x")
    if spec.style in ("craftsman", "cottage"):
        chimney = material("smoked fired brick", (.334, .209, .147), .88)
        for i in range(math.ceil((spec.rise + .14 - .23) / .099)):
            main_roof.box((x + width * .19, y + length * .63, z + height + .25 + i * .099),
                          (.53 - .009 * (i % 2), .62, .094), chimney if i % 4 else deep)
        main_roof.box((x + width * .19, y + length * .63, z + height + spec.rise + .17), (.64, .71, .12), foot)
    for side in (-1, 1):
        xx = x + side * (width / 2 + .29)
        inlet_y = y + length - .43
        eaves.tube([(xx, y + .055, z + height - .17), (xx, y + length + .06, z + height - .18)],
                   .032, accent, 9)
        eaves.tube([(xx, inlet_y, z + height - .19), (xx - side * .22, inlet_y, z + height - .40),
                    (xx - side * .22, inlet_y, z + .37), (xx + side * .04, inlet_y, z + .16)], .034, accent, 8)
    main_roof.finish(export, bevel=.005)
    eaves.finish(export)

    porch = Part("Front and rear porches with spaced tongue boards", key + ".porches", 1.13)
    railings = Part("Porch rails and framed piers", key + ".rails", .88)
    porch_bounds = []
    for side, room in ((-1, 0), (1, length)):
        porch_width = width * (.87 if side < 0 and spec.style == "craftsman" else .70 if side < 0 else .59)
        porch_depth = (1.55 if spec.style == "craftsman" else 1.34) if side < 0 else 1.05
        inner_y = y + room
        edge_y = inner_y + side * porch_depth
        xa, xb = x - porch_width / 2, x + porch_width / 2
        ya, yb = sorted((inner_y, edge_y))
        porch_bounds.append({"minXY": [xa, ya], "maxXY": [xb, yb], "floor": z + .007,
                             "centerStairX": x, "stairWidth": 1.56, "run": porch_depth,
                             "rails": [[(edge_x, inner_y, z), (edge_x, edge_y, z)] for edge_x in (xa + .12, xb - .12)]})
        flat(porch, xa, xb, ya, yb, z - .035, .18, wood_dark, foot)
        n = math.ceil(porch_depth / .125)
        for i in range(n):
            a, b = ya + i * (yb - ya) / n, ya + (i + 1) * (yb - ya) / n
            flat(porch, xa, xb, a + .003, b - .003, z + .007, .051, wood, wood_dark)
        for index, xc in enumerate((xa + .12, xb - .12)):
            railings.box((xc, edge_y - side * .13, z + .26), (.212, .216, .57), foot)
            railings.box((xc, edge_y - side * .13, z + 1.37), (.134, .134, 1.78), trim)
            railings.box((xc, edge_y - side * .13, z + .576), (.227, .227, .105), accent)
            for k in range(6):
                railings.box((xc, inner_y + side * ((k + 1) * porch_depth / 8), z + .32),
                             (.042, .046, .56), trim)
            railings.tube([(xc, inner_y, z + .63), (xc, edge_y - side * .07, z + .63)], .036, accent, 6)
            xx = xa + .12 if index == 0 else xb - .12
            end_x = x - .78 if index == 0 else x + .78
            railings.tube([(xx, edge_y - side * .05, z + .68), (end_x, edge_y - side * .05, z + .68)], .035, accent, 7)
        lo, hi = sorted((inner_y + (-side) * .02, edge_y + side * .20))
        near = z + 2.49
        far = z + 2.25
        zl, zh = (far, near) if side < 0 else (near, far)
        slab(porch, [(xa - .25, lo, zl), (xb + .25, lo, zl), (xb + .25, hi, zh), (xa - .25, hi, zh)],
             .11, roof, trim)
        for i in range(3):
            a, b = sorted((edge_y + side * i * .24, edge_y + side * (i + 1) * .24))
            flat(porch, x - .78, x + .78, a, b, z - .13 * (i + 1), .15, wood, wood_dark)
    porch.finish(export, bevel=.006).modifiers["Edge catchlights"].segments = 1
    railings.finish(export, bevel=.007).modifiers["Edge catchlights"].segments = 1
    number = lettering(export, "Enamel house number", key + ".number", spec.address,
                       (x, y - .155, z + 2.43), .158, .31, brass, depth=.003)
    number.data.resolution_u, number.data.bevel_resolution = 6, 1

    if spec.style == "lookout":
        roof_deck = Part("Flush accessible roof terrace and timber deck", key + ".roof_deck", 1.64)
        a, b, c, d = x - width / 2, x + width / 2, y, y + 3.70
        top = z + height
        flat(roof_deck, a, b, c, d, top - .018, .23, foot, trim)
        for i in range(34):
            edge = c + i * (d - c) / 34
            flat(roof_deck, a, b, edge + .002, edge + (d - c) / 34 - .002, top, .041,
                 wood if i % 7 else wood_dark, wood_dark)
        rails = Part("Roof observation safety rails and barrel pergola", key + ".roof_rail", 1.2)
        roof_guards = []
        for xx in (a + .11, b - .11):
            positions = [(xx, c + .08 + i * .85, top) for i in range(5)]
            rail(rails, positions, accent, trim)
            roof_guards.append(positions)
        for xa, xb in [(a + .11, x - 1.62), (x + 1.62, b - .11)]:
            positions = [(xa, c + .11, top), (xb, c + .11, top)]
            rail(rails, positions, accent)
            roof_guards.append(positions)
        positions = [(a + .11 + i * (width - .22) / 6, d - .14, top) for i in range(7)]
        rail(rails, positions, accent)
        roof_guards.append(positions)
        for xx in (a + .36, b - .36):
            for yy in (d - .27, d - 1.47):
                rails.box((xx, yy, top + 1.16), (.114, .116, 2.32), trim)
            rails.box((xx, d - .86, top + 2.28), (.127, 1.62, .146), trim)
        for i in range(9):
            yy = d - 1.56 + i * .19
            rails.box((x, yy, top + 2.39), (width - .42, .068, .087), trim)
        roof_deck.finish(export)
        rails.finish(export, bevel=.008).modifiers["Edge catchlights"].segments = 1
        flowering_planter(export, palette, key + ".roof_roses", (x - 2.44, y + 1.85), top, .73, 218)
        flowering_planter(export, palette, key + ".roof_cream", (x + 2.44, y + 1.85), top, .73, 229)
    else:
        garden = Part("Raised front herb bed, pavers, and pickets", key + ".garden", 1.16)
        soil = material("garden mulch", (.146, .109, .070), .94)
        leaves = material("garden rosemary leaves", (.152, .255, .128), .83)
        for side in (-1, 1):
            cx = x + side * (width * .5 - .52)
            ground = z - .31
            garden.box((cx, y - 1.87, ground), (1.42, .78, .24), wood_dark)
            garden.box((cx, y - 1.87, ground + .121), (1.29, .63, .028), soil)
            for i in range(5):
                ellipsoid(garden, (cx - .51 + i * .264, y - 1.89 + (i % 3) * .06, ground + .247),
                          (.165, .187, .212 if i % 2 else .14), leaves, 5, 9, i + 504)
            scene_x = x + side * (width * .5 + .125)
            for i in range(19):
                yy = y - 1.77 + i * .177
                garden.box((scene_x, yy, ground + .40), (.035, .081, .79), trim)
                garden.turned((scene_x, yy, ground), [(.052, .77), (.036, .827), (.004, .864)], trim, 4)
            garden.box((scene_x, y - .16, ground + .58), (.051, 3.28, .081), accent)
            garden.box((scene_x, y - .16, ground + .24), (.051, 3.28, .081), accent)
        for i in range(6):
            flat(garden, x - .57, x + .57, y - 3.97 + i * .272, y - 3.71 + i * .272,
                 z - .39 + min(.07, i * .028), .12, foot)
        garden.finish(export, bevel=.008).modifiers["Edge catchlights"].segments = 1
        flowering_planter(export, palette, key + ".porch_flowers", (x + width * .29, y - .71), z, 1.01, len(spec.key) * 12)
    min_x, max_x = x - width / 2, x + width / 2
    z0, z1 = z - .46, z + height - (.025 if spec.style == "lookout" else 0)
    shell_walls = [
        {"name": "street-facing wall", "minXYZ": [min_x, y-.06, z0], "maxXYZ": [max_x, y+.16, z1]},
        {"name": "garden-facing wall", "minXYZ": [min_x, y+length-.16, z0], "maxXYZ": [max_x, y+length+.06, z1]},
        {"name": "west side wall", "minXYZ": [min_x-.06, y, z0], "maxXYZ": [min_x+.16, y+length, z1]},
        {"name": "east side wall", "minXYZ": [max_x-.16, y, z0], "maxXYZ": [max_x+.06, y+length, z1]},
    ]
    return {"name": spec.title, "collection": export.name, "anchor": spec.at, "front": "-Y",
            "shellMinXY": [x - width / 2, y], "shellMaxXY": [x + width / 2, y + length],
            "floor": z, "eave": z + height, "frontDoor": [x, y, z], "backDoor": [x, y + length, z],
            "porches": porch_bounds, "shellWalls": shell_walls,
            "roofGuards": roof_guards if spec.style == "lookout" else []}


def nearest_point(x, y, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    alpha = min(1, max(0, ((x-a[0])*dx + (y-a[1])*dy) / (dx*dx + dy*dy)))
    return (math.hypot(a[0] + dx * alpha - x, a[1] + dy * alpha - y), a[2] + (b[2] - a[2]) * alpha)


def ground_height(x, y):
    ground = min(3.81, max(-.13, .027 + max(0, y) * .083 + x * .025))
    ground += .06 * math.sin(x * .54 + y * .43) + .076 * math.sin(x * .29 - y * .37)
    for spec in HOMES:
        cx, cy, z = spec.at
        if abs(x - cx) < spec.width / 2 + .82 and cy - 4 < y < cy + spec.length + 1.23:
            border = max(0, abs(x-cx) - spec.width*.5, cy - y - 2, y - cy - spec.length)
            ground = min(ground, z - .32 + border * .025)
    distance, route_z = min(nearest_point(x, y, a, b) for _, a, b in ROUTE)
    if distance <= 2.15:
        ground = min(ground, route_z - .08)
    return ground


def landscape_height(x, y):
    distance = math.hypot(max(-10 - x, x - 15, 0), max(-y, y - 41, 0))
    weight = max(0, 1 - distance / 7)
    blended = -1.10 + (ground_height(x, y) + 1.10) * weight * weight * (3 - 2 * weight)
    if y < -3 and -11.23 < x < -9.31:
        return min(blended, -.87)
    if -3 <= y < 0 and x < 1.60:
        # Keep the transition under the existing service lane, stair and ramp meshes.
        service_grade = -.82 + min(1, max(0, (x + 8.6) / 7)) * .88
        return min(blended, service_grade - .05)
    return blended


def build(export, palette):
    from PublicRealm import leaf_spray_material
    leaf_card = leaf_spray_material(palette)
    path_collection = collection(export, "Alder Walk grade and climb", (0, 0, 0))
    planting = collection(export, "Hillside retaining walks and trees", (0, 0, 0))
    paving = palette.surface("Alder Walk lightly brushed concrete", "ashlar", 3487, 1024, virtual=True)
    curbs = palette.plain("Alder Walk standing curb", (.410, .384, .315), .85)
    rail_mat = palette.plain("Hillside green painted railing", (.098, .174, .137), .52, .45)
    meadow = palette.surface("Hillside dry foothill grass", "meadow", 792, 2048, virtual=True)
    earth = palette.plain("Hillside dry foothill bare soil", (.22, .158, .087), .95)
    cut_stone = palette.plain("Alder Walk natural cut stone", (.366, .347, .284), .92)
    trimmed = palette.plain("Alder Walk wall seat cap", (.499, .468, .373), .85)
    slope = Part("Continuous accessible grade with flush landings", "district.homes.route", 1.64)
    base_pads = [(-1.6, 1.6, 8, 11.2, 1.18), (7.8, 11, 8, 11.2, 2.17),
                 (7.8, 11, 19.2, 22.4, 3.37)]
    for min_x, max_x, min_y, max_y, height in base_pads:
        flat(slope, min_x, max_x, min_y, max_y, height, .24, paving, curbs)
    ramps = [ROUTE[i] for i in (0, 3, 6, 8)]
    for _, start, end in ramps:
        ribbon(slope, start, end, ROUTE_WIDTH, .24, paving, curbs)
    slope.finish(path_collection)

    railing = Part("Continuous safety rails with open turning corners", "district.homes.route_rails", .9)
    retain = Part("Retaining block courses follow the raised grade", "district.homes.retaining", 1.38)
    guards, retaining = [], []
    for band, (name, a, b) in enumerate(ramps):
        horizontal = a[1] == b[1]
        direction = 1 if horizontal else 0
        span = math.dist(a[:2], b[:2])
        count = max(2, round(span / .9))
        for side in (-1, 1):
            offset = side * (ROUTE_WIDTH * .5 - .055)
            data = []
            for i in range(count + 1):
                t = i / count
                x = a[0] + (b[0] - a[0]) * t + (offset if direction == 0 else 0)
                y = a[1] + (b[1] - a[1]) * t + (offset if direction == 1 else 0)
                height = a[2] + (b[2] - a[2]) * t
                data.append((x, y, height))
                if i != count:
                    center = (x + ((span / count) / 2 if horizontal else 0), y + ((span / count) / 2 if not horizontal else 0))
                    low = ground_height(*center) - .05
                    z = height + (b[2] - a[2]) / (2 * count) - .10
                    blocks = max(0, math.ceil((z - low) / .206))
                    for row in range(blocks):
                        h = min(.207, z - (low + row * .206))
                        if h <= 0:
                            break
                        size = (span / count - .012, .175, h) if horizontal else (.175, span / count - .012, h)
                        retain.box((*center, low + row * .206 + h * .5), size, cut_stone if (row + i) % 5 else trimmed)
            rail(railing, data, rail_mat, curbs)
            label = name + (" north/east" if side > 0 else " south/west")
            guards.append({"name": label, "centerline": [data[0], data[-1]], "width": .10, "height": 1.08})
            retaining.append({"name": label, "topCenterline": [(x,y,z-.10) for x,y,z in data],
                              "bottomZ": [ground_height(x,y)-.05 for x,y,_ in data], "width": .175})
    for i, polyline in enumerate([((-1.55, 8, 1.18), (-1.55, 11.14, 1.18), (1.55, 11.14, 1.18)),
                                  ((7.85, 8.05, 2.17), (10.95, 8.05, 2.17), (10.95, 11.14, 2.17)),
                                  ((7.85, 19.2, 3.37), (7.85, 22.4, 3.37)),
                                  ((10.95, 19.2, 3.37), (10.95, 22.4, 3.37))]):
        rail(railing, polyline, rail_mat, curbs)
        guards.append({"name": f"landing guard {i+1}", "centerline": polyline, "width": .10, "height": 1.08})
    railing.finish(path_collection)
    retain.finish(planting, bevel=.009, virtual=True).modifiers["Edge catchlights"].segments = 1

    terrain = Part("Graded foothill and fitted garden slopes", "district.homes.terrain", 7.4)
    xs, ys = 67, 89
    for j in range(ys):
        y = -7 + j * 55 / (ys - 1)
        for i in range(xs):
            x = -17 + i * 39 / (xs - 1)
            terrain.vertices.append((x, y, landscape_height(x, y)))
    for j in range(ys - 1):
        for i in range(xs - 1):
            first = j * xs + i
            # Preserve collision triangles. Force an unbroken XY chart even on steep banks.
            for ids in ([first, first + 1, first + xs + 1], [first, first + xs + 1, first + xs]):
                uv = [tuple(c / terrain.period for c in terrain.vertices[k][:2]) for k in ids]
                terrain.face(ids, meadow, True, uv)
    terrain.finish(planting)
    frontage = Part("Lark house lower garden grade", "district.homes.frontage", terrain.period)
    flat(frontage, 2.29, 10.3, -3.26, .003, .033, .23, meadow, earth)
    frontage.finish(planting, bevel=.009)

    for i, (x, y, width, height) in enumerate([(-13.05, 10.6, 3.50, 5.34), (2.8, 15.3, 2.83, 4.21),
                                                (12.8, 16.4, 3.62, 5.38), (13.0, 27.1, 4.02, 5.55),
                                                (-.92, 25.7, 3.88, 5.61), (-5.5, 27.9, 3.21, 4.46),
                                                (12.4, 37.1, 3.25, 4.64)]):
        z = ground_height(x, y)
        tree = collection(planting, f"Madrone slope alder {i+1}", (x, y, z))
        alder(tree, palette, f"district.homes.alder.{i:02}", (x, y, z), width, height, 169 + i * 13, leaf_card)
    address = Part("Alder Walk neighborhood blade", "district.homes.wayfinding", .95)
    bronze = palette.plain("Hillside wayfinding bronze", (.285, .205, .096), .53, .57)
    x, y, h = -2.15, .32, .19
    address.box((x, y, h + 1.05), (.09, .103, 2.07), rail_mat)
    address.box((x, y, h + 1.79), (1.17, .105, .32), rail_mat)
    address.finish(planting, bevel=.012)
    lettering(planting, "Alder Walk sign face", "district.homes.wayfinding.label", "ALDER WALK",
              (x, y - .068, h + 1.79), .153, .99, bronze, depth=.003)

    houses = [build_house(export, palette, spec) for spec in HOMES]
    for i, centerline in enumerate(houses[-1]["roofGuards"]):
        guards.append({"name": f"roof guard {i+1}", "centerline": centerline, "width": .10, "height": 1.08})
    return {
        "anchor": [0, 0, 0], "coordinates": "Hillside local meters Z-up; translate to PublicRealm hillsideWorldOffset",
        "entry": list(ROUTE[0][1]), "roofDeck": list(ROUTE[-1][2]), "homes": houses,
        "routeCenterline": [list(ROUTE[0][1]), *(list(b) for _, a, b in ROUTE)],
        "collision": {
            "rampWidth": ROUTE_WIDTH, "rampThickness": .24,
            "guards": guards, "retainingWalls": retaining,
            "ramps": [{"name": name, "start": a, "end": b,
                       "grade": (b[2] - a[2]) / math.dist(a[:2], b[:2])} for name, a, b in ramps],
            "landings": [{"minXY": [x, y], "maxXY": [a, b], "top": height} for x, a, y, b, height in base_pads],
            "roofDeck": {"minXY": [HOMES[-1].at[0] - HOMES[-1].width / 2, HOMES[-1].at[1]],
                         "maxXY": [HOMES[-1].at[0] + HOMES[-1].width / 2, HOMES[-1].at[1] + 3.70],
                         "top": 4.60, "protectedEdges": ["left", "right", "far"], "entryClearWidth": 3.24},
        },
    }
