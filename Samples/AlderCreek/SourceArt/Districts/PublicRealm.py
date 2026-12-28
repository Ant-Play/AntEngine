"""Orpheum plaza, curb-to-curb main street, and the east service connection."""

from pathlib import Path
import math
import random

import numpy as np
import bpy

from DistrictGeometry import alder, collection, flat, flowering_planter, rail, ribbon
from RoadProfile import CARRIAGEWAY, road_z
from TownGeometry import Part, lettering
from TownMaterials import png
from StreetSurfaces import material as street_finish
import Foothills


HILLSIDE_WORLD_OFFSET = (30.60, 13.0, .84)
FRONT_CROSSWALK = 8.5
WEST_CROSSWALK = -5.6
CROSSINGS = (WEST_CROSSWALK, FRONT_CROSSWALK)
FORECOURT_X = (-6.45, 6.45)
FORECOURT_Y = (-12.485, -10.03)
FORECOURT_BANDS = ((-12.473, -12.397), (-10.098, -10.03))
STOREFRONT_WALK_EDGE = -.015
ROAD_Y = (CARRIAGEWAY[0][0], CARRIAGEWAY[-1][0])
ROAD_REPEAT_METRES = 15.0
CROSSWALK_YZ = [(-1.2, .021), (-2.15, .029), (-3.04, -.14),
                (-5.1, -.128), (-6.5, -.111), (-8.8, -.139), (-9.82, -.14), (-10.71, .029), (-11.85, .021)]
CROSSWALK_ROUTE = [(FRONT_CROSSWALK, y, z) for y, z in CROSSWALK_YZ]
WEST_CROSSWALK_ROUTE = [(WEST_CROSSWALK, y, z) for y, z in CROSSWALK_YZ]
CINEMA_TO_DINER_ROUTE = [(0, -12.45, .024), (0, -11.85, .024),
                        *reversed(CROSSWALK_ROUTE), (14, -1.20, .021), (14, -.03, .021)]
SERVICE_ROUTE = [(16.30, 7.92, .02), (16.30, 11.08, .02), (22.0, 11.08, .02),
                 (29.0, 11.08, .90), (30.60, 11.08, .90), (30.60, 13.0, .90)]
DINER_SIDE_ROUTE = [(20.30, 11.08, .021), (20.30, 6.0, .021), (20.30, -.02, .021), (20.30, -1.20, .021)]
PRINTWORKS_TO_CINEMA_ROUTE = [(-11.0, -1.20, .021), *WEST_CROSSWALK_ROUTE,
                             (0.0, -11.85, .024), (0.0, -12.45, .024)]


def road_material(palette):
    return street_finish(palette, "Main Street granite aggregate", "asphalt", 7.2, 612, size=2048, virtual=True)


def leaf_spray_material(palette):
    material = palette.plain("Alder street branch leaf spray", (1, 1, 1), .73, double=True)
    recipe = palette.cache / "alder-street-leaf-spray-v2.png"
    if not recipe.is_file():
        size = 512
        field = np.arange(size, dtype=np.float32) / (size - 1)
        u, v = field[None, :], field[:, None]
        rng = np.random.default_rng(202)
        alpha = np.zeros((size, size), dtype=np.float32)
        color = np.broadcast_to((.30, .41, .20), (size, size, 3)).copy()
        rachis = .50 + .055 * np.sin(math.pi * v)
        stave = np.clip((.007 - np.abs(u - rachis)) * size + .5, 0, 1) * ((v > .028) & (v < .95))
        color[stave > 0] = (.38, .34, .19)
        alpha = np.maximum(alpha, stave)
        shades = np.array(((.25, .40, .15), (.39, .55, .17), (.53, .61, .24), (.32, .48, .15)), dtype=np.float32)
        for row in range(9):
            for side in (-1, 1):
                sy = .098 + row * .086 + (.026 if side < 0 else 0)
                sx = .50 + .055 * math.sin(math.pi * sy)
                dx = side * rng.uniform(.32, .46) * (1 - .032 * row)
                dy = rng.uniform(.10, .22) * (1 - .029 * row)
                span = math.hypot(dx, dy)
                t = ((u - sx) * dx + (v - sy) * dy) / (span * span)
                w = ((u - sx) * dy - (v - sy) * dx) / span
                t01 = np.clip(t, 0, 1)
                # Alder leaf widens toward the tip and has a shallow serrated edge.
                outline = (.062 + .007 * (row % 3)) * np.maximum(0, np.sin(math.pi * t01 ** 1.33)) ** .71
                outline *= 1 + .055 * np.sin(math.tau * 14 * t01)
                opacity = np.clip((outline - np.abs(w)) * size + .5, 0, 1) * ((t > 0) & (t < 1))
                spine = np.exp(-np.abs(w) * 690) * (1 - t01)
                branch_veins = np.exp(-np.abs(np.sin(math.tau * (6 * t + 15 * np.abs(w)))) * 12) * (1 - t01)
                leaf = shades[(row + (side > 0)) % len(shades)] * (
                    .82 + .17 * np.cos(w * 16) + .13 * spine + .10 * branch_veins)[..., None]
                paint = opacity > alpha
                color[paint] = leaf[paint]
                alpha = np.maximum(alpha, opacity)
        png(recipe, np.rint(np.clip(np.dstack((color, alpha)), 0, 1) * 255).astype(np.uint8))
    image = bpy.data.images.load(str(recipe), check_existing=True)
    image["antId"] = "alder.district.street.leaf_spray"
    image.pack()
    tree = material.node_tree
    leaves = tree.nodes.new("ShaderNodeTexImage")
    leaves.image = image
    leaves.label = "Alder leaf color, veins and coverage"
    shader = tree.nodes.get("Principled BSDF")
    tree.links.new(leaves.outputs["Color"], shader.inputs["Base Color"])
    cutoff = tree.nodes.new("ShaderNodeMath")
    cutoff.operation = "GREATER_THAN"
    cutoff.inputs[1].default_value = .45
    tree.links.new(leaves.outputs["Alpha"], cutoff.inputs[0])
    tree.links.new(cutoff.outputs[0], shader.inputs["Alpha"])
    return material


def light(export, palette, index, position):
    x, y, z = position
    iron = palette.plain("Street lamp painted iron", (.079, .096, .094), .31, .69)
    brass = palette.plain("Street lamp rim bronze", (.243, .161, .067), .39, .54)
    opal = palette.plain("Street lamp opal glazing", (.72, .63, .423), .37, .04, (.40, .26, .115))
    lamp = Part("Orpheum district cast luminaire", f"district.street.lamp.{index:02}", 1.5)
    lamp.turned((x, y, z), [(.29, 0), (.28, .09), (.22, .22), (.165, .43), (.14, .50), (.094, .54),
                (.09, 1.11), (.074, 3.06), (.068, 3.20), (.115, 3.29)], iron, 18)
    lamp.turned((x, y, z), [(.15, .49), (.154, .532), (.092, .56)], brass, 18)
    lamp.tube([(x, y, z + 3.20), (x, y - .19, z + 3.55), (x, y - .64, z + 3.63), (x, y - .85, z + 3.46)], .042, iron)
    lamp.turned((x, y - .85, z), [(.084, 3.03), (.15, 3.075), (.23, 3.30), (.21, 3.36)], opal, 16)
    lamp.turned((x, y - .85, z), [(.217, 3.31), (.247, 3.38), (.19, 3.47), (.09, 3.52)], iron, 16)
    lamp.turned((x, y - .85, z), [(.147, 3.068), (.131, 3.103)], brass, 16)
    lamp.finish(export)


def bench(export, palette, index, x, y):
    iron = palette.plain("Public bench cast ends", (.081, .112, .103), .42, .6)
    wood = street_finish(palette, "Public bench oiled slats", "timber", 1., 126)
    part = Part("Slatted plaza bench", f"district.street.bench.{index:02}", 1.0)
    for off in (-.66, .66):
        for depth in (-.18, .19):
            part.box((x + off, y + depth, .26), (.075, .083, .49), iron)
        part.tube([(x + off, y - .31, .44), (x + off, y - .2, .69), (x + off, y + .11, .70),
                   (x + off, y + .23, .48)], .025, iron, 8)
        part.box((x + off, y + .28, .63), (.06, .067, .73), iron)
    for i in range(6):
        part.box((x, y + (i - 2.5) * .079, .482), (1.73, .064, .051), wood)
    for i in range(4):
        part.box((x, y + .286 + i * .012, .662 + i * .086), (1.73, .045, .069), wood)
    part.finish(export, bevel=.006, virtual=True)


def drain(export, palette, key, center, aligned_y=False):
    x, y, z = center
    frame = palette.plain("Storm drain cast iron", (.105, .114, .109), .63, .55)
    dark = palette.plain("Storm drain recess", (.006, .009, .009), .88)
    part = Part("Slotted city drain", key, .7)
    def box(cx, cy, cz, a, b, c, mat):
        if aligned_y:
            part.box((x + cy, y + cx, z + cz), (b, a, c), mat)
        else:
            part.box((x + cx, y + cy, z + cz), (a, b, c), mat)
    box(0, 0, -.075, .68, .36, .05, dark)
    for s in (-1, 1):
        box(0, s * .167, 0, .70, .034, .037, frame)
        box(s * .334, 0, 0, .034, .30, .037, frame)
    for i in range(11):
        box(-.302 + .06 * i, 0, 0, .029, .30, .028, frame)
    part.finish(export, bevel=.003)


def build(export, palette):
    asphalt = road_material(palette)
    sidewalk = street_finish(palette, "Sidewalk pale pea concrete", "concrete", 1.65, 402)
    curb = street_finish(palette, "Curb sand concrete", "concrete", 1.65, 402, (.91, .935, .97))
    dark_curb = palette.plain("Curb recess and repair", (.309, .300, .255), .9)
    apron = street_finish(palette, "Back lane wash concrete", "concrete", 1.65, 402, (.64, .68, .65))
    soil = palette.plain("Public terrace native ground", (.279, .254, .165), .95)
    paver = [street_finish(palette, f"Orpheum forecourt paver {i + 1}", "clay", .9, 207, hsv) for i, hsv in enumerate((
        (.53, .28, .16), (.405, .17, .096), (.54, .305, .19), (.43, .255, .16), (.68, .38, .22)))]
    white = street_finish(palette, "Traffic marking off-white", "clay", .9, 207, (.83, .82, .78))
    yellow = street_finish(palette, "Traffic marking oxidized amber", "clay", .9, 207, (.98, .58, .058))
    metal = palette.plain("Service railing sage iron", (.099, .147, .113), .51, .4)
    road_set = collection(export, "Main Street road and curbs", (0, 0, 0))
    plaza_set = collection(export, "North square and south cinema forecourt", (0, 0, 0))
    service_set = collection(export, "Diner service lane and stairs", (16.30, 10.0, 0))

    road = Part("Crowned two-way Main Street asphalt", "district.street.asphalt", 3.6)
    carriageway = CARRIAGEWAY
    for (a, ha), (b, hb) in zip(carriageway, carriageway[1:]):
        ribbon(road, (-25, (a + b) * .5, (ha + hb) * .5), (35, (a + b) * .5, (ha + hb) * .5),
               b - a, .17, asphalt)
        # Connect each camber endpoint with explicit faces so marked surfaces stay on the crown.
        for vertex in range(len(road.vertices) - 8, len(road.vertices)):
            x, y, z = road.vertices[vertex]
            thickness = .17 if vertex >= len(road.vertices) - 4 else 0
            road.vertices[vertex] = (x, y, (ha if y < (a + b) * .5 else hb) - thickness)
        mat, smooth, _ = road.styles[-6]
        road.styles[-6] = (mat, smooth, [((x + 25) / ROAD_REPEAT_METRES, (y - ROAD_Y[0]) / (ROAD_Y[1] - ROAD_Y[0]))
                                         for x, y, _ in road.vertices[-8:-4]])
    road.finish(road_set)

    cuts = [(x - 1.53, x + 1.53) for x in CROSSINGS]
    ends = [limit for x_range in cuts for limit in x_range]

    def sections(a, b, extra_breaks=()):
        breaks = sorted({a, b, *(x for x in (*ends, *extra_breaks) if a < x < b)})
        return [(left, right, any(x0 <= (left + right) * .5 <= x1 for x0, x1 in cuts))
                for left, right in zip(breaks, breaks[1:])]

    def sidewalk_strip(part, a, b, material, top, gap):
        for south in (False, True):
            for left, right, ramp in sections(a, b, FORECOURT_X if south else ()):
                if not south and part is walk and right > -7.08 and left < 7.08:
                    continue
                y0, y1 = ((-12.3, -10.71 if ramp else -10) if south else
                          (-2.15 if ramp else -2.82, STOREFRONT_WALK_EDGE))
                if south and FORECOURT_X[0] <= left and right <= FORECOURT_X[1]:
                    # The forecourt supplies the visible slab through this part of the sidewalk.
                    y0 = max(y0, FORECOURT_Y[1])
                if right - left > gap * 2 and y1 - y0 > gap * 2:
                    flat(part, left + gap, right - gap, y0 + gap, y1 - gap, top, .16, material, dark_curb)

    walk = Part("Concrete sidewalks with chamfered expansion joints", "district.street.sidewalk", 1.65)
    for i in range(56):
        a = -25 + i * 60 / 56
        b = -25 + (i + 1) * 60 / 56
        sidewalk_strip(walk, a, b, sidewalk, .021, .008)
    walk.finish(road_set, bevel=.004).modifiers["Edge catchlights"].segments = 1
    grit = Part("Continuous walk joints and slab underlay", "district.street.sidewalk_bed", 1.65)
    sidewalk_strip(grit, -25, 35, dark_curb, .017, 0)
    grit.finish(road_set)

    curb_parts = Part("Curb and lowered crosswalk ramps", "district.street.curbs", 1.1)
    for side, y in ((1, -2.91), (-1, -9.95)):
        for left, right, ramp in sections(-25, 35):
            if ramp:
                outer, inner = (y - .13, y + .76) if side > 0 else (y + .13, y - .76)
                x = (left + right) * .5
                ribbon(curb_parts, (x, outer, -.14), (x, inner, .029), right - left, .06, curb, dark_curb)
                continue
            n = math.ceil((right - left) / 1.65)
            for i in range(n):
                a, b = left + (right - left) * i / n, left + (right - left) * (i + 1) / n
                curb_parts.box(((a + b) / 2, y, -.063), (b - a - .016, .187, .167), curb)
    curb_parts.finish(road_set, bevel=.009).modifiers["Edge catchlights"].segments = 2
    tactile = Part("Crosswalk textured curb warning tiles", "district.street.tactile", .45)
    tactile_y = [-2.59, -10.27]
    for crossing in CROSSINGS:
        for y in tactile_y:
            for row in range(4):
                for i in range(26):
                    tactile.turned((crossing + (i - 12.5) * .105, y + (.038 * (row - 1.5)), -.05),
                                   [(.020, -.004), (.018, .010), (.010, .017)], yellow, 7)
    tactile.finish(road_set)

    paint = Part("Crosswalk ladder and center line", "district.street.traffic_paint", .66)
    for crossing in CROSSINGS:
        for i in range(14):
            y = -9.65 + i * .49
            ribbon(paint, (crossing, y, road_z(y) + .004),
                   (crossing, y + .255, road_z(y + .255) + .004), 2.68, .0015, white)
    for center in (-23.5, -18.3, -13.0, -8.7, -2.5, 2.6, 14.5, 19.7, 24.9, 30.1):
        y = -6.51
        flat(paint, center - 1.1, center + 1.1, y - .035, y + .035, road_z(y) + .004, .0015, yellow)
    for a, b, ramp in sections(-25, 35):
        if ramp:
            continue
        y = -6.37
        flat(paint, a, b, y - .035, y + .035, road_z(y) + .004, .0015, yellow)
    paint.finish(road_set)

    def plaza_surface(part, a, b, y0, y1, z, thickness, material, south):
        for left, right, ramp in sections(a, b):
            low = max(y0, -2.15) if ramp and not south else y0
            high = min(y1, -10.71) if ramp and south else y1
            if high - low > .004 and right - left > .004:
                flat(part, left, right, low, high, z, thickness, material, sidewalk)

    plaza = Part("North public square offset terracotta pavers", "district.street.plaza", .9)
    rng = random.Random(729)
    for i in range(43):
        for j in range(11):
            x = -7 + i * .327 + (.035 if j % 2 else 0)
            y = -2.79 + j * .251
            plaza_surface(plaza, x, x + .318, y, y + .241, .023 + rng.uniform(0, .002), .093,
                          paver[rng.randrange(len(paver))], False)
    for y in (-2.815, -.038):
        plaza_surface(plaza, -7.03, 7.07, y - .036, y + .036, .024, .09, curb, False)
    plaza.finish(plaza_set, bevel=.003).modifiers["Edge catchlights"].segments = 1

    forecourt = Part("Orpheum south forecourt and flush threshold", "district.street.cinema_plaza", .9)
    plaza_surface(forecourt, *FORECOURT_X, *FORECOURT_Y, .020, .29, sidewalk, True)
    for i in range(40):
        for j in range(9):
            x = -6.42 + i * .321 + (.02 if j % 2 else 0)
            y = -12.46 + j * .271
            # Both finishes share a height. Cut each paver at the borders before beveling.
            low = max(y, FORECOURT_BANDS[0][1] + .003)
            high = min(y + .260, FORECOURT_BANDS[1][0] - .003)
            plaza_surface(forecourt, x, x + .308, low, high, .024, .056, paver[rng.randrange(len(paver))], True)
    for low, high in FORECOURT_BANDS:
        plaza_surface(forecourt, -6.43, 6.43, low, high, .024, .055, curb, True)
    forecourt.finish(plaza_set, bevel=.003).modifiers["Edge catchlights"].segments = 1

    street_trees = [(-13.8, -1.62, .023, 3.9, 5.25), (-8.93, -2.28, .025, 3.28, 4.65),
                    (10.78, -2.03, .025, 3.18, 4.46), (20.45, -11.18, .023, 3.30, 4.80),
                    (-11.46, -11.08, .023, 3.45, 4.42)]
    grates = Part("Cast tree grates with divided apertures", "district.street.tree_grate", .8)
    leaf_card = leaf_spray_material(palette)
    for i, (x, y, ground, width, height) in enumerate(street_trees):
        tree = collection(plaza_set, f"Street alder {i + 1}", (x, y, ground))
        alder(tree, palette, f"district.street.alder.{i:02}", (x, y, ground), width, height, 112 + i * 19, leaf_card)
        grates.box((x, y, ground + .03), (1.06, 1.06, .055), metal)
        grates.box((x, y, ground + .069), (.57, .57, .018), soil)
        for s in (-1, 1):
            for k in range(8):
                v = -.49 + k * .14
                grates.box((x + v, y + s * .416, ground + .064), (.018, .221, .025), metal)
                grates.box((x + s * .416, y + v, ground + .064), (.221, .018, .025), metal)
    grates.finish(plaza_set, bevel=.0025, virtual=True).modifiers["Edge catchlights"].segments = 1

    lamp_x = (-18.4, -7.9, 7.48, 19.9, 29.4)
    for i, x in enumerate(lamp_x):
        light(plaza_set, palette, i, (x, -2.30, .023))
    bench(plaza_set, palette, 0, -2.85, -1.66)
    bench(plaza_set, palette, 1, 4.29, -2.07)
    planters = [(-6.54, -.61, 1.35), (6.46, -.68, 1.36), (10.1, -.38, 1.64),
                (-7.29, -11.08, 1.36), (18.9, -2.32, 1.35)]
    for i, (x, y, length) in enumerate(planters):
        flowering_planter(plaza_set, palette, f"district.street.flowerbox.{i:02}", (x, y), .025, length, 91 + i)

    kiosk = Part("Film district enamel directory", "district.street.wayfinding", .68)
    ivory = palette.plain("Wayfinding old ivory enamel", (.78, .715, .542), .40, .05)
    dark = palette.plain("Wayfinding pine enamel", (.085, .199, .147), .41, .13)
    sign_x, sign_y = 8.01, -1.17
    kiosk.tube([(sign_x, sign_y, .02), (sign_x, sign_y, 2.55)], .064, metal, 12)
    kiosk.box((sign_x, sign_y, 2.32), (1.075, .078, .36), dark)
    kiosk.box((sign_x, sign_y - .044, 2.32), (1.02, .009, .30), dark)
    kiosk.box((sign_x, sign_y, 1.92), (.86, .070, .27), dark)
    kiosk.finish(plaza_set, bevel=.021)
    for title, words, suffix, yy, zz, height, width in [
        ("Main Street direction label", "MAIN STREET", "main", -.05, 2.32, .145, 1.02),
        ("Orpheum plaza direction label", "ORPHEUM PLAZA", "plaza", -.042, 1.92, .12, .76),
    ]:
        text = lettering(plaza_set, title, "district.street.wayfinding." + suffix,
                         words, (sign_x, sign_y + yy, zz), height, width, ivory, depth=.003)
        text.data.resolution_u, text.data.bevel_resolution = 6, 1
    for i, x in enumerate((-16.4, -2.8, 11.3, 23.5)):
        drain(road_set, palette, f"district.street.stormdrain.{i:02}", (x, -3.19, -.143))

    service = Part("Service lane with drainage edge and diner passage", "district.service.lane", 2.0)
    flat(service, -6.5, 22.0, 10.0, 13.0, .02, .30, apron, dark_curb)
    flat(service, 14.94, 17.66, 7.92, 10.0, .02, .30, apron, dark_curb)
    flat(service, 22.0, 24.7, 12.14, 13.0, .02, .30, apron, dark_curb)
    flat(service, 29.0, 32.20, 10.0, 13.0, .90, .25, apron, dark_curb)
    flat(service, 29.0, 32.20, 10.0, 13.0, .64, .94, dark_curb)
    ribbon(service, (22.0, 11.08, .02), (29.0, 11.08, .90), 2.16, .24, apron, dark_curb)
    for x in (23.4, 25.1, 26.8, 28.4):
        top = .02 + (x - 22) / 7 * .88 - .13
        for y in (10.49, 11.62):
            service.box((x, y, (top - .28) / 2), (.52, .47, top + .28), dark_curb)
    for i in range(6):
        a, b = 24.7 + i * .7167, min(29.0, 24.7 + (i + 1) * .7167)
        step_z = .02 + (i + 1) * (.88 / 6)
        flat(service, a, b, 12.10, 13.0, step_z, step_z + .29, apron, dark_curb)
    service.finish(service_set)
    return_walk = Part("Paved return walk outside the Redbird east wall", "district.service.return_walk", 1.52)
    flat(return_walk, 19.49, 21.18, STOREFRONT_WALK_EDGE, 10.043, .021, .29, apron, dark_curb)
    for j in range(10):
        y = j + .026
        flat(return_walk, 19.50, 21.17, y, y + .016, .023, .008, dark_curb)
    return_walk.finish(service_set)
    rails = Part("Service stairs and public ramp rail", "district.service.rail", .9)
    guards = [
        ("service ramp south", [(22 + i, 10.035, .02 + i * .88 / 7) for i in range(8)]),
        ("service stair north", [(24.72 + i * .71, 12.92, .16 + i * .88 / 6) for i in range(7)]),
        ("between ramp and stairs", [(22.1, 12.12, .02 + .1 * .88 / 7), (23.6, 12.12, .02 + 1.6 * .88 / 7),
                                    (25.0, 12.12, .02 + 3 * .88 / 7), (26.5, 12.12, .02 + 4.5 * .88 / 7), (28.9, 12.12, .887)]),
    ]
    for _, positions in guards:
        rail(rails, positions, metal, dark_curb)
    rails.finish(service_set, bevel=.004).modifiers["Edge catchlights"].segments = 1
    gutter = Part("Service concrete trench and construction seams", "district.service.gutter", 1.2)
    flat(gutter, -6.2, 21.8, 12.60, 12.75, .025, .047, dark_curb)
    for i in range(-2, 7):
        flat(gutter, i * 3.15, i * 3.15 + .018, 10.02, 12.58, .024, .01, dark_curb)
    gutter.finish(service_set)
    for i, x in enumerate((-4.3, 4.96, 14.73, 21.15)):
        drain(service_set, palette, f"district.service.drain.{i:02}", (x, 12.53, .024))

    marks = Part("Service door threshold stripes", "district.service.door_stripes", .9)
    for i in range(7):
        flat(marks, 15.44 + i * .248, 15.44 + i * .248 + .143, 8.01, 8.30, .024, .002, yellow)
    marks.finish(service_set)

    horizon = Foothills.build(export, palette)

    return {
        "anchor": [0, 0, 0], "coordinates": "Blender world, meters, Z-up, street-facing front -Y",
        "hillsideWorldOffset": HILLSIDE_WORLD_OFFSET, "serviceRouteCenterline": SERVICE_ROUTE,
        "frontCrosswalkCenterX": FRONT_CROSSWALK,
        "crosswalkRouteCenterline": CROSSWALK_ROUTE,
        "westCrosswalkCenterX": WEST_CROSSWALK,
        "westCrosswalkRouteCenterline": WEST_CROSSWALK_ROUTE,
        "cinemaToDinerRouteCenterline": CINEMA_TO_DINER_ROUTE,
        "dinerOutsideReturnCenterline": DINER_SIDE_ROUTE,
        "printworksToCinemaCenterline": PRINTWORKS_TO_CINEMA_ROUTE,
        "cinema": {"anchor": [0, -12.45, 0], "rotationDegreesAroundZ": 180,
                   "entranceFacing": "+Y", "southForecourtMinXY": [-6.45, -12.485],
                   "southForecourtMaxXY": [6.45, -10.03], "forecourtTop": .024},
        "horizon": horizon,
        "guards": [{"name": name, "centerline": positions, "width": .11, "height": 1.08}
                   for name, positions in guards],
        "blockers": [
            *({"name": f"street alder {i+1} trunk base", "centerXY": [x, y], "radius": width * .06,
               "base": z, "height": min(2.25, height * .62)} for i, (x, y, z, width, height) in enumerate(street_trees)),
            *({"name": f"public lamp {i+1}", "centerXY": [x, -2.30], "radius": .29,
               "base": .023, "height": 1.70} for i, x in enumerate(lamp_x)),
            *({"name": f"public flowerbox {i+1}", "minXYZ": [x-length/2, y-.303, .025],
               "maxXYZ": [x+length/2, y+.303, .51]} for i, (x, y, length) in enumerate(planters)),
            *({"name": f"plaza bench {i+1}", "minXYZ": [x-.87, y-.34, .025],
               "maxXYZ": [x+.87, y+.34, .96]} for i, (x, y) in enumerate(((-2.85, -1.66), (4.29, -2.07)))),
            {"name": "public wayfinding pole", "centerXY": [sign_x, sign_y], "radius": .065, "base": .02, "height": 2.55},
        ],
        "collision": [
            {"name": "north sidewalk and plaza", "top": .021, "minXY": [-25, -2.82], "maxXY": [35, -.015]},
            {"name": "south sidewalk", "top": .021, "minXY": [-25, -12.3], "maxXY": [35, -10]},
            {"name": "south cinema forecourt", "top": .024, "minXY": [-6.45, -12.485], "maxXY": [6.45, -10.03]},
            {"name": "main street roadway", "minX": -25, "maxX": 35, "surfaceProfileYZ": carriageway},
            *({"name": f"crosswalk x={x} north curb ramp", "start": [x, -3.04, -.14],
               "end": [x, -2.15, .029], "width": 3.06, "thickness": .06} for x in CROSSINGS),
            *({"name": f"crosswalk x={x} south curb ramp", "start": [x, -9.82, -.14],
               "end": [x, -10.71, .029], "width": 3.06, "thickness": .06} for x in CROSSINGS),
            {"name": "diner back door passage", "top": .02, "minXY": [14.94, 7.92], "maxXY": [17.66, 10]},
            {"name": "service lane", "top": .02, "minXY": [-6.5, 10], "maxXY": [22, 13]},
            {"name": "Redbird east outside return", "top": .021, "minXY": [19.49, -.04], "maxXY": [21.18, 10.043],
             "clearWidthMeters": 1.69},
            {"name": "east service ramp", "start": [22, 11.08, .02], "end": [29, 11.08, .90], "width": 2.16, "thickness": .24},
            {"name": "east service stair base", "top": .02, "minXY": [22, 12.14], "maxXY": [24.7, 13]},
            {"name": "east service stairs", "minXY": [24.7, 12.10], "maxXY": [29, 13], "steps": 6, "bottom": .02, "top": .90},
            {"name": "east high landing", "top": .90, "minXY": [29, 10], "maxXY": [32.20, 13]},
        ],
    }
