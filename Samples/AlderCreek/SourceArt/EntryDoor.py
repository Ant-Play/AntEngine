"""A commercial 53-inch glazed leaf. Local origin is the lower left hinge pin."""

from TownGeometry import Part, lettering


def build(collection, palette):
    metal = palette.plain("Satin nickel door rail", (.45, .51, .49), .32, .85)
    black = palette.plain("Vulcanized glazing gasket", (.022, .03, .026), .74)
    brass = palette.plain("Hand polished bronze", (.49, .31, .12), .27, .82)
    glass = palette.thin_glass()
    leaf = Part("01 | Stiles, kick plate, hinges and bent pull", "door.leaf")
    w = 1.32
    for x in (.039, w - .039):
        leaf.box((x, 0, 1.15), (.078, .079, 2.30), metal)
    for z, h in ((.116, .232), (1.04, .066), (2.244, .112)):
        leaf.box((w / 2, 0, z), (w, .081, h), metal)
    for x in (.091, w - .091):
        leaf.tube([(x, 0, .22), (x, 0, 2.19)], .012, black, 10)
    for z in (.225, 1.15, 2.07):
        leaf.turned((.012, -.049, z), [(.024, 0), (.032, .016), (.032, .12), (.023, .136)], brass, 18)
    for side in (-1, 1):
        y = side * .044
        leaf.tube([(1.195, y, .912), (1.195, y + side * .067, .931), (1.195, y + side * .083, .954),
                   (1.195, y + side * .083, 1.238), (1.195, y + side * .066, 1.260), (1.195, y, 1.28)], .016, brass, 16)
    leaf.box((1.196, -.05, 1.46), (.124, .018, .276), brass)
    lettering(collection, "Engraved push plate", "door.push", "PUSH", (1.196, -.061, 1.47), .034, .092, black, depth=.001)
    leaf.finish(collection, .009)
    panel = Part("02 | Clear storefront lite", "door.glass")
    panel.panel([(.086, 0, .227), (w - .086, 0, .227), (w - .086, 0, 2.191), (.086, 0, 2.191)], glass,
                [(0, 0), (1, 0), (1, 1), (0, 1)])
    panel.finish(collection)


def guest_book(collection, palette):
    wood = palette.plain("Weathered cedar", (.25, .125, .060), .74)
    brass = palette.plain("Oxidized desk brass", (.42, .30, .13), .39, .79)
    cover = palette.plain("Logbook worn leather", (.19, .041, .027), .62)
    paper = palette.plain("Guest register paper", (.83, .76, .57), .86)
    ink = palette.plain("Graphite and ink", (.065, .084, .077), .79)
    stand = Part("Lookout desk and open trail register", "lookout.register")
    for x in (-.30, .30):
        for y in (-.20, .20):
            stand.box((x, y, .48), (.07, .07, .96), wood)
    stand.box((0, 0, .96), (.82, .61, .07), wood)
    stand.box((0, 0, 1.010), (.56, .40, .034), cover)
    for side in (-1, 1):
        for i in range(6):
            stand.box((side * (.130 + i * .0005), 0, 1.032 + i * .002), (.255 - i * .0005, .372 - i * .001, .003), paper)
        for i in range(12):
            y = -.149 + i * .026
            stand.box((side * .13, y, 1.045), (.204, .0015, .0009), ink)
    stand.tube([(.24, -.23, 1.01), (.16, -.21, 1.021), (.04, -.22, 1.04), (-.07, -.15, 1.048)], .002, ink, 8)
    stand.tube([(-.07, -.15, 1.051), (-.14, -.015, 1.05)], .005, brass, 8)
    stand.box((0, -.30, .885), (.66, .024, .082), brass)
    lettering(collection, "Embossed register plaque", "lookout.plaque", "LOOKOUT  REGISTER",
              (0, -.319, .884), .048, .57, ink, depth=.001)
    stand.finish(collection, .003)
