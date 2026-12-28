"""A hand-lettered print shop, courtyard roll gate and the delivery lane's cutout wire panels."""

from TownGeometry import Part, lettering


def build(collection, palette):
    brick = palette.surface("Fired foothill brick", "brick", 93, 2048, virtual=True)
    painted = palette.plain("Cypress painted timber", (.061, .197, .172), .66)
    trim = palette.plain("Ochre sign gilding", (.78, .52, .215), .48, .23)
    ivory = palette.plain("Linen signpaint", (.83, .74, .54), .67)
    roof = palette.plain("Zinc coping", (.30, .35, .36), .49, .74)
    tar = palette.plain("Weathered roof felt", (.10, .11, .105), .92)
    dark = palette.plain("Shop interior shadow", (.065, .075, .062), .72)
    timber = palette.plain("Oiled shelving", (.27, .145, .087), .61)
    paper = palette.plain("Deckle paper", (.74, .64, .42), .87)
    red = palette.plain("Cinnabar poster ink", (.43, .085, .043), .63)
    wire = palette.surface("Galvanized diamond mesh", "wire", 181, 1024)
    shell = Part("01 | Brick shell, storefront and deep window reveals", "printworks.shell")
    shell.box((0, 3.3, -.075), (7.8, 6.6, .15), dark)
    shell.box((0, 3.3, 5.07), (7.8, 6.6, .14), tar)
    for x in (-3.8, 3.8):
        shell.box((x, 3.3, 2.55), (.2, 6.6, 5.1), brick)
    shell.box((0, 6.5, 3.68), (7.8, .2, 2.84), brick)
    shell.box((-2.38, 6.5, 1.15), (3.04, .2, 2.30), brick)
    shell.box((2.72, 6.5, 1.15), (2.36, .2, 2.30), brick)
    shell.box((0, .13, 4.36), (7.8, .28, 1.48), brick)
    for x in (-3.70, 3.70):
        shell.box((x, .03, 1.84), (.41, .43, 3.7), brick)
    for x in (-2.14, 2.14):
        shell.box((x, .06, .38), (2.78, .19, .76), painted)
        shell.box((x, .02, .82), (2.83, .31, .10), trim)
        for offset in (-1.34, 0, 1.34):
            shell.box((x + offset, .045, 1.97), (.082, .16, 2.28), painted)
        shell.box((x, .0, 2.65), (2.78, .17, .09), painted)
    shell.box((0, .03, 3.15), (7.12, .30, .74), painted)
    shell.finish(collection, .017)

    cornice = Part("02 | Corbelled brickwork, coping and ridge vents", "printworks.cornice")
    for z, w, depth, h, mat in ((3.65, 7.84, .43, .14, trim), (4.57, 7.93, .44, .12, brick),
                              (4.76, 8.02, .54, .12, brick), (4.91, 8.12, .59, .13, roof), (5.10, 8.22, .66, .10, roof)):
        cornice.box((0, .09, z), (w, depth, h), mat)
    for i in range(24):
        x = (i - 11.5) * .322
        cornice.box((x, -.025, 4.60), (.16, .47, .25), brick)
        cornice.box((x, -.07, 4.73), (.23, .49, .11), brick)
    for x, y in ((-2.1, 4), (2, 5.7)):
        cornice.turned((x, y, 5.14), [(.21, 0), (.24, .04), (.144, .09), (.144, .42),
                         (.265, .47), (.248, .52), (.09, .59)], roof, 40)
    cornice.tube([(3.69, -.18, 4.96), (3.85, -.18, 4.65), (3.85, -.18, .32), (3.85, -.41, .16)], .051, roof, 16)
    cornice.finish(collection, .014, virtual=True)
    lettering(collection, "Gold leaf shop name", "printworks.name", "CREEKSIDE  PRINT  WORKS", (0, -.145, 3.17),
              .49, 6.16, ivory, depth=.008)
    lettering(collection, "Painted established date", "printworks.date", "E S T .    1 9 4 8", (0, -.044, 4.16),
              .21, 2.9, trim, depth=.003)
    display = Part("03 | Map drawers, typesetter cabinets and window prints", "printworks.display")
    for side in (-1, 1):
        x = 2.10 * side
        display.box((x, 1.35, .61), (2.71, .82, 1.22), timber)
        for drawer in range(4):
            display.box((x, .922, .23 + drawer * .236), (2.53, .052, .174), painted)
            for dx in (-.78, .78):
                display.box((x + dx, .874, .23 + drawer * .236), (.18, .05, .025), trim)
        for i in range(3):
            px = x + (i - 1) * .6
            display.box((px, 1.18, 1.69), (.53, .065, .74), timber)
            display.box((px, 1.135, 1.69), (.475, .03, .68), paper)
            display.emboss([(px - .176, 1.49), (px + .173, 1.49), (px + .07, 1.8), (px - .025, 1.69)],
                           1.11, .012, red if i == 1 else painted)
    display.finish(collection, .014)

    yard = Part("04 | Lane gate and double-sided diamond fabric", "printworks.gate", 1)
    for x in (-3.65, -1.83, .0):
        yard.tube([(x, 7.06, 0), (x, 7.06, 2.12)], .046, roof, 20)
        yard.turned((x, 7.06, 2.12), [(.054, 0), (.053, .018), (.013, .045)], roof, 20)
    for z in (.12, 1.99):
        yard.tube([(-3.68, 7.06, z), (.04, 7.06, z)], .026, roof, 16)
    for a, b in ((-3.60, -1.88), (-1.78, -.05)):
        yard.panel([(a, 7.06, .15), (b, 7.06, .15), (b, 7.06, 1.96), (a, 7.06, 1.96)], wire,
                   [(a, 0), (b, 0), (b, 1.81), (a, 1.81)])
    yard.finish(collection)
