"""Meters, right-handed Z-up. Ground and ramps are authored with their traffic surface on top."""

import math
import random

import bpy
from mathutils import Vector

from TownGeometry import Part


def collection(parent, label, anchor=None):
    result = bpy.data.collections.new(label)
    parent.children.link(result)
    if anchor is not None:
        result.instance_offset = anchor
        result.asset_mark()
    return result


def slab(part, corners, thickness, top, side=None):
    """Extrude closed counterclockwise top vertices downward. Give top and fascia separate slots."""
    n, first = len(corners), len(part.vertices)
    part.vertices.extend(corners)
    part.vertices.extend((x, y, z - thickness) for x, y, z in corners)
    part.face(range(first, first + n), top)
    part.face(range(first + 2 * n - 1, first + n - 1, -1), side or top)
    for i in range(n):
        j = (i + 1) % n
        part.face((first + i, first + n + i, first + n + j, first + j), side or top)


def flat(part, x0, x1, y0, y1, z, thickness, top, side=None):
    slab(part, [(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)], thickness, top, side)


def ribbon(part, start, end, width, thickness, top, side=None):
    dx, dy = end[0] - start[0], end[1] - start[1]
    length = math.hypot(dx, dy)
    ox, oy = -dy / length * width / 2, dx / length * width / 2
    slab(part, [(start[0] - ox, start[1] - oy, start[2]), (end[0] - ox, end[1] - oy, end[2]),
                (end[0] + ox, end[1] + oy, end[2]), (start[0] + ox, start[1] + oy, start[2])], thickness, top, side)


def ellipsoid(part, center, radii, material, rings=5, spans=9, seed=None):
    rng = random.Random(seed) if seed is not None else None
    first = len(part.vertices)
    x, y, z = center
    for ring in range(1, rings):
        theta = math.pi * ring / rings
        for s in range(spans):
            phi = math.tau * s / spans
            factor = rng.uniform(.89, 1.13) if rng else 1
            part.vertices.append((x + radii[0] * math.sin(theta) * math.cos(phi) * factor,
                                  y + radii[1] * math.sin(theta) * math.sin(phi) * factor,
                                  z + radii[2] * math.cos(theta) * factor))
    top, bottom = len(part.vertices), len(part.vertices) + 1
    part.vertices.extend(((x, y, z + radii[2]), (x, y, z - radii[2])))
    for i in range(spans):
        j = (i + 1) % spans
        part.face((top, first + i, first + j), material, smooth=True)
        for ring in range(rings - 2):
            a, b = first + ring * spans, first + (ring + 1) * spans
            part.face((a + i, b + i, b + j, a + j), material, smooth=True)
        end = first + (rings - 2) * spans
        part.face((bottom, end + j, end + i), material, smooth=True)


def rail(part, positions, finish, toe=None):
    for x, y, ground in positions:
        part.box((x, y, ground + .52), (.075, .075, 1.04), finish)
    part.tube([(x, y, z + 1.04) for x, y, z in positions], .041, finish, sides=8)
    if toe:
        part.tube([(x, y, z + .14) for x, y, z in positions], .027, toe, sides=8)
    for low, high in zip(positions, positions[1:]):
        a, b = Vector(low), Vector(high)
        count = max(1, round((b - a).length / .16))
        for i in range(1, count):
            x, y, z = a.lerp(b, i / count)
            part.box((x, y, z + .55), (.027, .027, .82), finish)


def flowering_planter(export, palette, key, xy, surface=0.02, length=1.55, seed=0):
    x, y = xy
    obj = Part("Slatted cedar planter", key + ".box", .8)
    finish = palette.plain("Planter honey cedar", (.30, .151, .079), .69)
    dark = palette.plain("Planter endgrain", (.185, .088, .043), .75)
    soil = palette.plain("Planter dark soil", (.062, .042, .028), .94)
    obj.box((x, y, surface + .1), (length - .08, .56, .17), dark)
    for side in (-1, 1):
        for row in range(4):
            obj.box((x, y + side * .278, surface + .18 + row * .083), (length, .051, .077), finish)
            obj.box((x + side * (length / 2 - .025), y, surface + .18 + row * .083), (.052, .55, .077), finish)
        for s in (-1, 1):
            obj.box((x + side * (length / 2 - .08), y + .24 * s, surface + .26), (.075, .075, .52), dark)
    obj.box((x, y, surface + .40), (length - .09, .49, .12), soil)
    obj.finish(export, bevel=.007)
    petals = [palette.plain("Planter nasturtium " + label, tint, .79, double=True) for label, tint in (
        ("orange", (.8, .245, .046)), ("apricot", (.83, .403, .108)), ("pink", (.63, .137, .230)), ("cream", (.88, .70, .40)))]
    leaf = palette.plain("Planter waxed leaves", (.084, .22, .071), .82, double=True)
    leaf_light = palette.plain("Planter young leaves", (.154, .315, .105), .8, double=True)
    centers = palette.plain("Planter flower centers", (.87, .59, .067), .82)
    plants = Part("Nasturtium leaves and blooms", key + ".blooms", .5)
    rng = random.Random(seed)
    for i in range(max(12, int(length * 14))):
        stem = (x + rng.uniform(-length * .44, length * .44), y + rng.uniform(-.2, .2), surface + .43)
        reach = rng.uniform(.075, .22)
        endpoint = (stem[0] + rng.uniform(-.07, .07), stem[1] + rng.uniform(-.08, .08), stem[2] + reach)
        plants.tube([stem, endpoint], .0045, leaf, sides=5)
        ellipsoid(plants, (stem[0] + .035, stem[1] - .025, stem[2] + reach * .64), (.049, .034, .012), leaf_light if i % 3 else leaf, 3, 7)
        if i % 3:
            phase = rng.random() * math.tau
            for petal in range(5):
                angle = phase + math.tau * petal / 5
                center = (endpoint[0] + .031 * math.cos(angle), endpoint[1] + .031 * math.sin(angle), endpoint[2] + .01)
                ellipsoid(plants, center, (.023, .024, .011), petals[i % len(petals)], 3, 7)
            ellipsoid(plants, endpoint, (.015, .015, .012), centers, 3, 7)
    plants.finish(export)


def alder_spray(part, base, direction, span, width_scale, roll, bend, material):
    length = direction.normalized()
    edge = length.cross(Vector((0, 0, 1))).normalized()
    if edge.length_squared < .5:
        edge = Vector((1, 0, 0))
    edge = edge * math.cos(roll) + length.cross(edge) * math.sin(roll)
    lift = edge.cross(length)
    half_width = edge * span * width_scale * .5
    a, b = base - half_width, base + half_width
    center = base + length * span * .50 + lift * span * bend
    c, d = center - half_width * .92, center + half_width * .92
    tip = base + length * span
    e, f = tip - half_width * .80, tip + half_width * .80
    part.panel([a, b, d, c], material, [(0, 0), (1, 0), (1, .5), (0, .5)])
    part.panel([c, d, f, e], material, [(0, .5), (1, .5), (1, 1), (0, 1)])


def bark_limb(part, points, widths, bark, sides=9):
    """Taper connected rings along each limb while keeping the bark grain vertical."""
    path = [Vector(pt) for pt in points]
    first = len(part.vertices)
    ref = (path[1] - path[0]).orthogonal().normalized()
    distance = 0
    for i, (point, radius) in enumerate(zip(path, widths)):
        tangent = (path[min(i + 1, len(path)-1)] - path[max(i - 1, 0)]).normalized()
        ref = (ref - ref.dot(tangent) * tangent).normalized()
        perpendicular = tangent.cross(ref)
        previous = distance
        if i:
            distance += (point - path[i - 1]).length
        for j in range(sides):
            a = math.tau * j / sides
            scale = radius * (1 + .106 * math.sin(5 * a + .38 * i))
            part.vertices.append(tuple(point + scale * (math.cos(a) * ref + math.sin(a) * perpendicular)))
        if i:
            start = first + (i - 1) * sides
            for j in range(sides):
                a, b = start + j, start + (j + 1) % sides
                u, v = j / sides, (j + 1) / sides
                part.face((a, b, b + sides, a + sides), bark, True,
                          ((u, previous), (v, previous), (v, distance), (u, distance)))
    part.face(reversed(range(first, first + sides)), bark)
    part.face(range(len(part.vertices) - sides, len(part.vertices)), bark)


def alder(export, palette, key, at, width, height, seed, leaf_card):
    from StreetSurfaces import material
    bark = material(palette, "Alder ridged gray bark", "bark", .9, 675, size=512)
    tips = palette.plain("Alder branch silver bark", (.126, .085, .051), .81)
    trunk = Part("Alder trunk and characteristic forks", key + ".trunk", .7)
    crown = Part("Distinct alder leaf mass", key + ".leaves", .7)
    rng = random.Random(seed)
    foot = Vector(at)
    spine = [foot + Vector((width * dx, width * dy, height * z)) for dx, dy, z in (
        (0, 0, -.02), (.003, -.005, .035), (.013, -.009, .16), (.006, .012, .34),
        (-.014, .01, .51), (.02, -.022, .68), (-.009, -.047, .83), (-.03, -.015, .96))]
    # Street trees are crown-lifted over pedestrian routes. Preserve the natural bends
    # above the clearance plane rather than flattening leaf cards against it.
    if key.startswith("district.street."):
        height += 1.36
        for i, point in enumerate(spine):
            point.z += 1.36 * min(i / 3, 1)
    diam = width * .042
    bark_limb(trunk, spine, [diam * f for f in (1.62, 1.24, 1., .94, .68, .49, .27, .055)], bark, 16)
    for j in range(7):
        angle = j * 2.3999
        radial = Vector((math.cos(angle), math.sin(angle), 0))
        bark_limb(trunk, [spine[0] + Vector((0, 0, .41)), foot + radial * .18 + Vector((0,0,.119)),
                          foot + radial * rng.uniform(.31, .49)], [.064,.086,.015], bark, 8)
    # Leave the street signs clear underneath, then spread tapered lateral branches
    # through irregular, offset foliage clusters. Sprays attach to twigs at both ends.
    for tier,(limbs,reach,z,root) in enumerate(((6,.45,.66,3),(7,.43,.79,4),(6,.34,.90,5),(4,.205,1.,6))):
        for i in range(limbs):
            angle = math.tau * (i + tier * .39) / limbs + rng.uniform(-.27,.27)
            radial = Vector((math.cos(angle), math.sin(angle), 0))
            cross = Vector((-radial.y,radial.x,0))
            base = spine[root].lerp(spine[root+1], rng.uniform(.06,.48))
            top = foot + radial * (width * reach * rng.uniform(.69,1.08))
            top.z += (z + rng.uniform(-.052,.072)) * height
            bow = base.lerp(top,.49) + cross * rng.uniform(-.27,.24)
            bow.z -= height * .043
            lift = bow.lerp(top,.48) - cross * rng.uniform(-.12,.12)
            bark_limb(trunk, [base,bow,lift,top], [diam*f for f in (.375,.24,.13,.032)], bark, 8)
            for spray in range(7):
                t = .10 + .138 * spray
                start = bow.lerp(lift, t*2) if t < .5 else lift.lerp(top, t*2-1)
                side = -1 if spray % 2 else 1
                tip = start + width * (cross * rng.uniform(.045,.158) * side + radial * rng.uniform(-.047,.107))
                tip.z += rng.uniform(-.33,.53)
                bend = start.lerp(tip,.46) - Vector((0,0,.069))
                bark_limb(trunk, [start,bend,tip], [.015,.009,.003], tips, 5)
                for j in range(7):
                    a = angle + (j + rng.uniform(-.36,.36)) * math.tau / 7
                    pitch = rng.uniform(-.76,1.25)
                    direction = Vector((math.cos(a)*math.cos(pitch), math.sin(a)*math.cos(pitch), math.sin(pitch)))
                    span = width * rng.uniform(.093,.168) * (1 - .055*tier)
                    origin = bend.lerp(tip,rng.random())
                    alder_spray(crown, origin, direction, span, rng.uniform(.76,1.06),
                                rng.uniform(-1.32,1.32), rng.uniform(-.25,.16), leaf_card)
    trunk.finish(export)
    crown.finish(export)
