"""The Orpheum. Editable facade, cantilever marquee and walk-in ticket lobby."""

import math

from mathutils import Vector
from TownGeometry import Part, lettering


def marquee_rail(part, outline, height, radius, material, sides=16):
    """Form one closed mitered rail around the marquee, with no end caps."""
    points = [Vector(point) for point in outline]
    rings = []
    for i, corner in enumerate(points):
        incoming = (corner - points[i-1]).normalized()
        outgoing = (points[(i+1) % len(points)] - corner).normalized()
        tangent = (incoming + outgoing).normalized()
        normal = Vector((-tangent.y, tangent.x))
        miter = normal.dot(Vector((-incoming.y, incoming.x)))
        ring = len(part.vertices)
        rings.append(ring)
        for j in range(sides):
            angle = j * math.tau / sides
            point = corner + normal * (radius * math.cos(angle) / miter)
            part.vertices.append((point.x, point.y, height + radius * math.sin(angle)))
    for first, second in zip(rings, rings[1:] + rings[:1]):
        for j in range(sides):
            k = (j + 1) % sides
            part.face((first+j, first+k, second+k, second+j), material, smooth=True)


def build(collection, palette):
    ivory = palette.surface("Ivory faience with mortar", "ceramic", 31, 1024, virtual=True)
    brick = palette.surface("Fired foothill brick", "brick", 93, 2048, virtual=True)
    floor = palette.surface("Honed lobby terrazzo", "terrazzo", 28)
    gold = palette.plain("Brushed champagne brass", (.72, .43, .16), .29, .83)
    bronze = palette.plain("Patinated bronze", (.125, .17, .135), .44, .68)
    jade = palette.plain("Bottle green enamel", (.022, .14, .112), .25, .42)
    cream = palette.plain("Warm marquee opal", (.94, .81, .57), .32, .12, (.55, .41, .21))
    ink = palette.plain("Letter board ink", (.022, .035, .043), .48)
    ember = palette.plain("Amber lamp filament", (.99, .56, .18), .24, .04, (.99, .72, .28))
    coral = palette.plain("Oxide red lacquer", (.47, .074, .048), .34, .2)
    velvet = palette.plain("Merlot auditorium velvet", (.19, .021, .042), .91)
    midnight = palette.plain("Midnight blue poster", (.027, .075, .13), .61)
    plaster = palette.plain("Tea rose lobby plaster", (.61, .37, .29), .81)

    shell = Part("01 | Ceramic front and masonry shell", "orpheum.shell")
    shell.box((0, 5, -.095), (12, 10, .19), floor)
    for side in (-1, 1):
        # The ceramic fascia owns the exterior corner; masonry starts behind it.
        shell.box((side * 5.88, 5.02, 3.938), (.20, 9.96, 7.924), brick)
        shell.box((side * 5.251, .16, 1.991), (1.35, .36, 4.018), ivory)
        shell.box((side * 5.251, -.08, .292), (1.48, .34, .576), jade)
    for x in (-3.83, 3.83):
        shell.box((x, .198, 1.842), (1.4, .36, 3.716), ivory)
    shell.box((0, .24, 5.51), (12, .48, 4.02), ivory)
    shell.box((0, 5.04, 7.5), (11.98, 9.92, .23), brick)
    shell.box((-3.4, 9.88, 3.7), (5.2, .24, 7.4), brick)
    shell.box((3.65, 9.88, 3.7), (4.7, .24, 7.4), brick)
    shell.box((.25, 9.88, 5.04), (2.6, .24, 4.72), brick)
    shell.box((0, 8.25, 3.03), (11.6, .2, 1.45), plaster)
    for x in (-4.28, 0, 4.28):
        shell.box((x, 8.25, 1.18), (2.85, .2, 2.36), plaster)
    shell.finish(collection, .028)

    cap = Part("02 | Stepped crown and carved sunbursts", "orpheum.crown")
    for z, width, depth, h, mat in ((6.55, 12.1, .63, .1, gold), (7.25, 12.28, .7, .17, ivory),
                (7.47, 12.48, .82, .18, jade), (7.64, 12.22, .74, .14, gold)):
        cap.box((0, .15, z), (width, depth, h), mat)
    for x, scale in ((-4.94, .65), (4.94, .65), (0, 1)):
        crown_z = 6.65
        for i, width in enumerate((2.6, 2.28, 1.87, 1.47, 1.08, .66, .3)):
            height = (.8 + i * .22) * scale
            reveal = i * .012
            cap.box((x, -.04 - i * .022, crown_z + (height + reveal) / 2),
                    (width * scale, .64, height - reveal), ivory if i % 2 == 0 else jade)
        cx, cz, r = x, 6.85, .95 * scale
        outline = [(cx - r, cz), (cx + r, cz)] + [(cx + r * math.cos(a * math.pi / 36), cz + r * math.sin(a * math.pi / 36))
                                             for a in range(1, 37)]
        cap.emboss(outline, -.53, .055, bronze)
        for k in range(1, 20):
            angle = math.pi * k / 20
            tip = (cx + math.cos(angle) * r, -.599, cz + math.sin(angle) * r)
            cap.tube([(cx, -.59, cz), tip], .016 * scale, gold, 10)
    for x in (-5.48, -5.18, 5.18, 5.48, -2.87, 2.87):
        for i in range(4):
            dx = (i - 1.5) * .049
            cap.box((x + dx, -.18, 5.31), (.029, .12, 2.35 - abs(i - 1.5) * .12), gold)
    cap.finish(collection, .018, virtual=True)

    canopy = Part("03 | Riveted marquee and soffit", "orpheum.marquee")
    outline = [(-4.83, -.23), (-4.83, -2.66), (-4.13, -3.33), (4.13, -3.33), (4.83, -2.66), (4.83, -.23)]
    for height, mat in ((3.37, bronze), (4.38, jade)):
        canopy.panel([(x, y, height) for x, y in (outline if height > 4 else reversed(outline))], mat)
    for (x, y), (xx, yy) in zip(outline, outline[1:] + outline[:1]):
        canopy.panel([(x, y, 3.38), (xx, yy, 3.38), (xx, yy, 4.37), (x, y, 4.37)], cream)
    for z, r, mat in ((3.36, .070, gold), (3.50, .035, jade), (4.24, .043, gold), (4.37, .082, jade)):
        marquee_rail(canopy, outline, z, r, mat)
    for z in (3.70, 3.89, 4.08):
        canopy.box((0, -3.34, z), (8.17, .012, .009), bronze)
    for x in (-3.9, -2.25, 2.25, 3.9):
        canopy.tube([(x, -2.82, 4.38), (x, -.22, 6.36)], .033, bronze, 16)
        canopy.turned((x, -2.82, 4.36), [(.095, 0), (.11, .03), (.06, .09)], gold, 20)
    for x in [i * .35 for i in range(-12, 13)]:
        for y in (-3.03, -1.07):
            canopy.turned((x, y, 3.23), [(.045, 0), (.071, .031), (.076, .076), (.047, .135)], ember, 18)
    canopy.finish(collection, .012, virtual=True)
    lettering(collection, "Orpheum channel letters", "orpheum.name", "ORPHEUM", (0, -.44, 5.74),
              1.14, 8.35, gold, depth=.085)
    lettering(collection, "Marquee upper line", "orpheum.bill.primary", "THE  LONG  WAY  WEST", (0, -3.37, 4.00), .24, 7.5, ink, depth=.008)
    lettering(collection, "Marquee lower line", "orpheum.bill.secondary", "FRI  +  SAT     /     7:30", (0, -3.37, 3.67), .19, 6.8, ink, depth=.008)

    lobby = Part("04 | Ticket island, counters and auditorium curtains", "orpheum.lobby")
    for x in (-5.67, 5.67):
        lobby.box((x, 4.04, 1.52), (.12, 8, 3.04), plaster)
        lobby.box((x, 4.04, .54), (.22, 8, 1.08), jade)
        lobby.box((x, 4.04, 1.10), (.28, 8, .07), gold)
    lobby.box((0, 3.82, 3.55), (11.72, 7.65, .16), plaster)
    lobby.box((0, 1.77, .48), (1.84, 1.76, .96), jade)
    for fluting in range(-15, 16):
        lobby.tube([(fluting * .056, .864, .09), (fluting * .056, .864, .94)], .018, bronze, 12)
    lobby.box((0, 1.75, 1.01), (2.1, 2, .11), gold)
    for x in (-.86, .86):
        for y in (.90, 2.58):
            lobby.tube([(x, y, 1.06), (x, y, 2.35)], .024, gold, 12)
    lobby.box((0, 1.75, 2.37), (2, 1.95, .12), jade)
    for col in (-1, 1):
        for i in range(34):
            x = col * 2.14 + (i - 16.5) * .050
            y = 8.34 + .09 * math.cos(i * .65)
            lobby.tube([(x, y, .04), (x, y, 2.35)], .044, velvet, 12)
    for i in range(4):
        y = 2.8 + i * 1.34
        lobby.turned((0, y, 3.33), [(.38, 0), (.48, .07), (.48, .13), (.33, .16)], cream, 32)
    lobby.finish(collection, .024)
    lettering(collection, "Box office brass lettering", "orpheum.ticket", "TICKETS", (0, .74, 2.38), .15, 1.66, gold, depth=.008)
    posters = Part("05 | Brass poster cases and illustrated programs", "orpheum.cases")
    for direction in (-1, 1):
        x = direction * 3.84
        posters.box((x, -.084, 1.83), (1.12, .14, 1.68), gold)
        posters.box((x, -.164, 1.83), (1.012, .05, 1.55), midnight if direction < 0 else coral)
        if direction < 0:
            posters.panel([(x - .458, -.199, 1.145), (x + .458, -.199, 1.145), (x + .458, -.199, 2.21), (x - .458, -.199, 2.21)],
                          palette.print_ink("LongWayWest"), [(0, 0), (1, 0), (1, 1), (0, 1)])
        else:
            for i in range(5):
                dx = (i - 2) * .17
                posters.emboss([(x + dx - .19, 1.43), (x + dx + .17, 1.43), (x + dx + .06, 1.99 + i * .047)],
                               -.20 - i * .001, .014, bronze if i % 2 else gold)
        for y in (-.24, -.22):
            posters.tube([(x - .58, y, 2.75), (x + .58, y, 2.75)], .043, gold)
        title = "WESTWARD" if direction < 0 else "MATINEE"
        lettering(collection, title + " poster type", "orpheum.poster." + title.lower(), title, (x, -.222, 2.35), .18, .92, cream, depth=.003)
    posters.finish(collection, .009)
    glazier = Part("07 | Brass lobby fanlights and sidelights", "orpheum.glass")
    glass = palette.thin_glass()
    for left, right in ((-3.10, -2.81), (-1.45, 1.45), (2.81, 3.10)):
        glazier.box(((left + right) * .5, .11, .17), (right - left, .095, .34), jade)
        glazier.panel([(left, .10, .34), (right, .10, .34), (right, .10, 2.37), (left, .10, 2.37)], glass)
        for x in (left, right):
            glazier.tube([(x, .095, .31), (x, .095, 2.40)], .027, gold)
    glazier.box((0, .102, 2.39), (6.23, .12, .10), bronze)
    for x in (-2.54, -1.27, 0, 1.27, 2.54):
        glazier.panel([(x - .59, .105, 2.45), (x + .59, .105, 2.45), (x + .59, .105, 3.22), (x - .59, .105, 3.22)], glass)
        glazier.tube([(x - .61, .095, 2.45), (x, .095, 3.19), (x + .61, .095, 2.45)], .017, gold)
    glazier.finish(collection, .007)
    service = Part("06 | Alley service exit, grilles and fire escape", "orpheum.service")
    for x in (-4.72, -2.56, 2.68, 4.85):
        service.box((x, 10.04, 3.9), (1.22, .14, 1.82), bronze)
        service.box((x, 10.13, 3.94), (1.02, .06, 1.61), midnight)
        for side in (-.33, 0, .33):
            service.box((x + side, 10.174, 3.95), (.027, .04, 1.54), bronze)
        for z in (3.50, 3.93, 4.35):
            service.box((x, 10.175, z), (1.02, .04, .025), bronze)
        service.box((x, 10.06, 2.96), (1.32, .30, .105), ivory)
    for i in range(13):
        height = .16 + i * .17
        service.box((-5.00 + i * .25, 10.59, height), (.278, 1.02, .056), bronze)
    service.tube([(-5.11, 11.09, 1.11), (-1.92, 11.09, 3.27)], .029, bronze)
    for i in range(5):
        x = -4.97 + i * .72
        h = .17 + (x + 4.97) * .68
        service.tube([(x, 11.09, h), (x, 11.09, h + 1.05)], .021, bronze)
    service.finish(collection, .009)
