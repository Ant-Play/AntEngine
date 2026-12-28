"""Redbird Diner. Walk-through counter service, upholstered booths and working kitchen entrance."""

import math

from TownGeometry import Part, lettering


def cushion(part, center, profile, width, material):
    x, y, z = center
    start, n = len(part.vertices), len(profile)
    for side in (-1, 1):
        part.vertices.extend((x + side * width / 2, y + dy, z + dz) for dy, dz in profile)
    part.face((start + i for i in reversed(range(n))), material)
    part.face((start + n + i for i in range(n)), material)
    for i in range(n):
        j = (i + 1) % n
        part.face((start + i, start + j, start + n + j, start + n + i), material, smooth=True)


def build(collection, palette):
    porcelain = palette.plain("Buttercream porcelain", (.86, .76, .53), .27, .12)
    teal = palette.plain("Sea glass counter enamel", (.055, .39, .33), .32, .46)
    red = palette.surface("Oxblood pleated vinyl", "vinyl", 134)
    brick = palette.surface("Fired foothill brick", "brick", 93, 2048, virtual=True)
    terrazzo = palette.surface("Honed lobby terrazzo", "terrazzo", 28)
    chrome = palette.plain("Polished diner chrome", (.72, .76, .78), .19, .92)
    iron = palette.plain("Blackened steel", (.043, .052, .048), .53, .73)
    lips = palette.plain("Cherry piping", (.40, .025, .03), .34, .14)
    boothbase = palette.plain("Muted oxblood plinth", (.19, .034, .031), .44, .24)
    lamp = palette.plain("Milk glass", (.86, .87, .75), .25, .08, (.48, .42, .28))
    gold = palette.plain("Honey brass", (.55, .38, .15), .31, .77)
    slate = palette.plain("Chalkboard", (.045, .084, .078), .86)
    ketchup = palette.plain("Ketchup glass", (.63, .041, .013), .27)
    coffee = palette.plain("Roasted coffee", (.054, .024, .011), .22)
    jam = palette.plain("Cherry pie filling", (.36, .039, .047), .32)
    crust = palette.plain("Baked pastry", (.68, .385, .13), .68)
    alloy = palette.plain("Brushed aluminum", (.49, .53, .54), .4, .82)
    charcoal = palette.plain("Checker charcoal", (.10, .14, .13), .44)

    shell = Part("01 | Porcelain facade, windows and rear door", "redbird.shell")
    shell.box((0, 4, -.095), (10.8, 8, .19), terrazzo)
    shell.box((0, 4, 3.62), (11.05, 8.27, .22), porcelain)
    for x in (-5.31, 5.31):
        shell.box((x, 4, 1.78), (.18, 8, 3.56), brick)
        shell.box((x * .974, 4, .53), (.17, 7.97, 1.06), teal)
        shell.box((x * .959, 4, 1.1), (.13, 7.97, .078), chrome)
    for x in (-3.04, 3.04):
        shell.box((x, .08, .465), (4.70, .20, .93), teal)
        shell.box((x, .08, 2.95), (4.70, .22, 1.07), porcelain)
        for i in range(7):
            shell.box((x, -.055, .14 + i * .103), (4.68, .07, .026), chrome)
        shell.box((x, -.055, .97), (4.75, .27, .07), chrome)
        for xp in (-2.28, -1.16, 0, 1.16, 2.28):
            shell.box((x + xp, -.014, 1.70), (.056, .13, 1.46), alloy)
        shell.box((x, 0, 2.25), (4.68, .13, .037), alloy)
    shell.box((0, 0, 2.98), (1.40, .22, 1.16), porcelain)
    shell.box((-1.91, 7.92, 1.79), (6.97, .16, 3.58), brick)
    shell.box((4.24, 7.92, 1.79), (2.3, .16, 3.58), brick)
    shell.box((2.30, 7.92, 2.90), (1.57, .16, 1.37), brick)
    shell.finish(collection, .022)
    glazing = Part("09 | Curved pharmacy-style picture windows", "redbird.glass")
    panes = palette.thin_glass()
    for cx in (-3.04, 3.04):
        steps = 32
        profile = [(cx - 2.28 + 4.56 * i / steps, -.051 - .21 * math.sin(math.pi * i / steps)) for i in range(steps + 1)]
        for (x, y), (xx, yy) in zip(profile, profile[1:]):
            glazing.panel([(x, y, 1.01), (xx, yy, 1.01), (xx, yy, 2.41), (x, y, 2.41)], panes)
        for z in (1.01, 2.25, 2.41):
            glazing.tube([(x, y, z) for x, y in profile], .018, chrome, 10)
        for x, y in profile[::8]:
            glazing.tube([(x, y, 1.02), (x, y, 2.40)], .019, alloy, 12)
    glazing.finish(collection)
    fascia = Part("02 | Streamline fascia and arrow sign", "redbird.fascia")
    for z, depth, mat in ((2.59, .37, chrome), (2.68, .45, teal), (3.23, .47, teal), (3.34, .42, chrome), (3.49, .57, porcelain)):
        fascia.box((0, -.065, z), (10.99, depth, .10), mat)
    fascia.box((0, -.18, 3.0), (10.83, .26, .56), boothbase)
    for side in (-1, 1):
        for i in range(4):
            fascia.box((side * (4.05 + i * .19), -.34, 2.78 + i * .034), (1.1 - i * .16, .07, .025), chrome)
    fascia.emboss([(-3.92, 3.5), (-3.08, 3.5), (-3.08, 4.46), (-2.94, 4.46),
                   (-3.47, 5.28), (-4.09, 4.46), (-3.92, 4.46)], -.52, .26, lips)
    fascia.tube([(-3.72, -.557, 3.78), (-3.72, -.557, 4.57), (-3.89, -.557, 4.57), (-3.49, -.557, 5.08),
                 (-3.13, -.557, 4.57), (-3.29, -.557, 4.57), (-3.29, -.557, 3.78)], .032, lamp)
    fascia.finish(collection, .022, virtual=True)
    lettering(collection, "Redbird porcelain script", "redbird.name", "Redbird", (0, -.38, 3.0), .55, 4.15, lamp, "Lobster-Regular", .029)
    lettering(collection, "Kitchen wordmark", "redbird.kitchen", "COUNTER  &  KITCHEN", (3.12, -.356, 3.0), .145, 2.75, porcelain, depth=.008)

    seating = Part("03 | Booths with welt seams and chrome legs", "redbird.booths", .62)
    tables = Part("04 | Formica tables, salt shakers and coffee cups", "redbird.tables")
    seat_profile = [(-.35, .02), (.29, .02), (.35, .082), (.34, .15), (.26, .186), (-.25, .197), (-.35, .155)]
    back_profile = [(-.13, 0), (.045, 0), (.12, .71), (.095, .79), (.035, .82), (-.027, .79), (-.15, .12)]
    for bay, y in enumerate((1.60, 4.10, 6.60)):
        bx = -3.77
        for face in (-1, 1):
            by = y + face * .77
            seating.box((bx, by, .233), (2.31, .60, .466), boothbase)
            cushion(seating, (bx, by, .44), seat_profile, 2.35, red)
            behind = by + face * .27
            profile = [(a * face, b) for a, b in back_profile]
            if face < 0:
                profile.reverse()
            cushion(seating, (bx, behind, .50), profile, 2.35, red)
            for i in range(11):
                x = bx - 1.065 + i * .213
                seating.tube([(x, behind - face * .13, .58), (x, behind - face * .045, 1.18),
                              (x, behind + face * .018, 1.27)], .009, lips, 10)
            seating.tube([(bx - 1.17, behind + face * .03, 1.31), (bx + 1.17, behind + face * .03, 1.31)], .014, porcelain, 12)
            # Polished aisle end with a rolled edge hides the upholstery attachment cleat.
            seating.box((bx + 1.168, by, .33), (.035, .54, .22), chrome)
            seating.tube([(bx + 1.187, by - .27, .43), (bx + 1.187, by + .27, .43)], .014, chrome)
        tables.box((bx, y, .785), (2.19, .80, .075), chrome)
        tables.box((bx, y, .832), (2.16, .77, .034), porcelain)
        for x in (bx - .71, bx + .71):
            tables.turned((x, y, .014), [(.107, 0), (.12, .025), (.054, .056), (.034, .75)], chrome, 24)
        for i, m in enumerate((porcelain, alloy, ketchup)):
            x, yy = bx - .66 + i * .109, y + .10
            tables.turned((x, yy, .85), [(.032, 0), (.041, .015), (.041, .09), (.029, .122), (.023, .128)], m, 20)
            tables.turned((x, yy, .967), [(.027, 0), (.032, .008), (.028, .025)], chrome, 18)
        for i in range(2):
            x, yy = bx + .17 + i * .38, y + (.16 if i else -.19)
            tables.turned((x, yy, .852), [(.127, 0), (.128, .012), (.085, .024)], porcelain, 32)
            tables.turned((x, yy, .87), [(.043, 0), (.064, .012), (.077, .108), (.079, .12)], porcelain, 32)
            tables.turned((x, yy, .982), [(.069, 0), (.069, .002)], coffee, 28)
            tables.tube([(x + .066, yy, .964), (x + .109, yy, .967), (x + .124, yy, .941),
                         (x + .114, yy, .909), (x + .065, yy, .902)], .011, porcelain, 12)
    seating.finish(collection, .014, virtual=True)
    tables.finish(collection, .009)

    counter = Part("05 | Lunch counter, swivel seats and pie stand", "redbird.counter", .75)
    counter.box((3.22, 4.12, .49), (1.2, 5.63, .98), teal)
    counter.box((3.22, 4.12, 1.01), (1.46, 5.78, .13), chrome)
    counter.box((3.22, 4.12, 1.093), (1.43, 5.74, .047), porcelain)
    for z in (.25, .33, .78, .86):
        counter.tube([(2.578, 1.4, z), (2.578, 6.86, z)], .022, alloy)
    counter.tube([(2.36, 1.5, .22), (2.36, 6.78, .22)], .031, chrome, 18)
    for i in range(5):
        x, y = 1.78, 1.97 + i * 1.04
        counter.turned((x, y, 0), [(.255, 0), (.262, .025), (.21, .055), (.114, .075), (.072, .15), (.064, .53), (.14, .57), (.253, .58)], chrome, 36)
        counter.turned((x, y, .57), [(.253, 0), (.273, .027), (.27, .08), (.244, .127), (.18, .14)], red, 36)
    counter.turned((3.16, 2.07, 1.117), [(.31, 0), (.34, .027), (.12, .079), (.09, .20), (.33, .229), (.37, .259)], chrome, 40)
    counter.turned((3.16, 2.07, 1.37), [(.28, 0), (.303, .024), (.282, .12)], crust, 40)
    counter.turned((3.16, 2.07, 1.473), [(.263, 0), (.267, .016)], jam, 36)
    for a in range(-2, 3):
        d = a * .091
        span = math.sqrt(.259**2 - d * d)
        counter.box((3.16 + d, 2.07, 1.502), (.025, span * 2, .023), crust)
        counter.box((3.16, 2.07 + d, 1.517), (span * 2, .026, .019), crust)
    counter.finish(collection, .014)

    kitchen = Part("06 | Back bar, checker backsplash and pendant shades", "redbird.bar")
    kitchen.box((4.79, 4.3, .49), (.72, 6.10, .98), alloy)
    for r in range(3):
        for c in range(21):
            kitchen.box((5.171, 1.28 + c * .291, 1.13 + r * .286), (.044, .288, .282), porcelain if (r + c) % 2 else charcoal)
    for y in (2.08, 3.25):
        kitchen.turned((4.66, y, 1.00), [(.149, 0), (.158, .09), (.143, .35), (.18, .41), (.16, .45), (.065, .48)], chrome, 32)
        kitchen.tube([(4.51, y, 1.15), (4.42, y, 1.15), (4.42, y, 1.09)], .033, iron)
    kitchen.box((4.69, 5.35, 1.18), (.5, 1.36, .38), alloy)
    for i in range(6):
        kitchen.box((4.68, 4.79 + i * .21, 1.387), (.41, .022, .014), iron)
    for y in (1.6, 4.1, 6.6):
        for x in (-3.77, 2.17):
            kitchen.tube([(x, y, 3.52), (x, y, 2.66)], .011, iron)
            kitchen.turned((x, y, 2.52), [(.24, 0), (.255, .025), (.19, .08), (.10, .154), (.041, .166)], teal, 32)
            kitchen.turned((x, y, 2.49), [(.13, 0), (.201, .027), (.2, .049)], lamp, 24)
    for y in (1.58, 4.5):
        kitchen.tube([(-.32, y, 3.51), (-.32, y, 2.80)], .009, gold, 12)
        kitchen.turned((-.32, y, 2.65), [(.168, 0), (.184, .035), (.123, .10), (.037, .16)], alloy, 32)
        kitchen.turned((-.32, y, 2.605), [(.106, 0), (.151, .02), (.155, .045)], lamp, 24)
    kitchen.finish(collection, .008)
    menu = Part("07 | Lettered wall menu", "redbird.menu")
    menu.box((-1.76, 7.72, 2.01), (3.68, .15, 1.60), gold)
    menu.box((-1.76, 7.615, 2.01), (3.53, .085, 1.46), slate)
    menu.finish(collection, .022)
    mural = Part("08 | Screen-printed local railway panorama and wall clock", "redbird.panorama")
    mural.box((-5.153, 4.13, 2.16), (.11, 4.75, 1.67), boothbase)
    mural.box((-5.087, 4.13, 2.16), (.045, 4.65, 1.57), gold)
    mural.panel([(-5.058, 1.845, 1.41), (-5.058, 6.415, 1.41), (-5.058, 6.415, 2.92), (-5.058, 1.845, 2.92)],
                palette.print_ink("FoothillLimited"), [(0, 0), (1, 0), (1, 1), (0, 1)])
    cx, cz = .55, 2.25
    for i in range(12):
        a = math.tau * i / 12
        radial = (math.sin(a), math.cos(a))
        x, z = cx + radial[0] * .48, cz + radial[1] * .48
        mural.tube([(cx + radial[0] * .255, 7.67, cz + radial[1] * .255), (x, 7.67, z)], .016, gold, 12)
    dial = [(cx + .282 * math.cos(a * math.tau / 72), cz + .282 * math.sin(a * math.tau / 72)) for a in range(72)]
    mural.emboss(dial, 7.61, .09, porcelain)
    for i in range(12):
        a = math.tau * i / 12
        mural.tube([(cx + math.sin(a) * .22, 7.60, cz + math.cos(a) * .22),
                    (cx + math.sin(a) * .252, 7.60, cz + math.cos(a) * .252)], .008, iron, 8)
    mural.tube([(cx - .122, 7.583, cz + .085), (cx, 7.583, cz), (cx + .171, 7.583, cz + .090)], .013, iron)
    mural.finish(collection, .007)
    for i, (words, w, h) in enumerate((("HOUSE SPECIALS", 2.75, .28), ("CHERRY PIE    4.50", 2.31, .16),
                                    ("FRESH COFFEE    2.00", 2.41, .16), ("BLUE PLATE    8.75", 2.32, .16))):
        lettering(collection, "Chalk menu " + str(i), "redbird.menu." + str(i), words, (-1.76, 7.559, 2.52 - i * .303), h, w, porcelain, depth=.003)
