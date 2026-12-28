"""South Main Street infill in Alder Creek world coordinates, meters and Z-up."""

from dataclasses import dataclass
import math

from DistrictGeometry import flat, slab
from TownGeometry import Part, lettering


FRONT = -12.45


@dataclass(frozen=True)
class Shop:
    key: str
    title: str
    trade: str
    x: float
    width: float
    depth: float
    height: float
    period: str
    face: tuple[float, float, float]
    trim: tuple[float, float, float]
    accent: tuple[float, float, float]


SHOPS = (
    Shop("hardware", "Hansen Hardware", "TOOLS - PAINT - SUPPLIES", -19.15, 7.40, 8.45, 5.75,
         "1931 Dry Goods Renovation", (.42, .257, .180), (.570, .406, .295), (.097, .152, .138)),
    Shop("apothecary", "Alder Apothecary", "PRESCRIPTIONS - SUNDRIES", -10.85, 8.90, 9.82, 7.31,
         "1918 Glazed Terra Cotta", (.220, .337, .323), (.681, .577, .438), (.107, .222, .204)),
    Shop("trust", "Foothill Trust", "SAVINGS AND TRUST", 10.72, 8.80, 10.18, 7.67,
         "1926 Neoclassical Brick", (.524, .432, .333), (.691, .633, .526), (.139, .223, .183)),
    Shop("elm_house", "Elm House", "ROOMS - POST DESK", 19.35, 8.18, 8.92, 6.63,
         "1954 Stucco Renovation", (.603, .458, .310), (.772, .677, .493), (.188, .303, .342)),
)


@dataclass(frozen=True)
class Opening:
    left: float
    right: float
    bottom: float
    top: float
    use: str


def add_face_grid(part, x0, x1, y, z0, z1, thickness, material, openings):
    # Split only at real jambs/sills. Window and door reveals keep the source mesh editable.
    levels = sorted({z0, z1, *(z for opening in openings for z in (opening.bottom, opening.top))})
    for low, high in zip(levels, levels[1:]):
        cut = sorted((o.left, o.right) for o in openings if o.bottom < (low + high) * .5 < o.top)
        runs = list(zip([x0, *(r for _, r in cut)], [*(l for l, _ in cut), x1]))
        for left, right in runs:
            if right - left > .004:
                part.box(((left + right) * .5, y, (low + high) * .5), (right - left, thickness, high - low), material)


def finish(part, export, bevel=0, segments=1, virtual=False):
    obj = part.finish(export, bevel=bevel, virtual=virtual)
    if bevel:
        obj.modifiers["Edge catchlights"].segments = segments
    modifier = obj.modifiers.new("Export tangents on triangles", "TRIANGULATE")
    modifier.quad_method = "FIXED"
    return obj


def label(export, name, key, words, anchor, height, width, material, script=False):
    obj = lettering(export, name, key, words, anchor, height, width, material,
                    font="Lobster-Regular" if script else "BebasNeue-Regular", depth=.012)
    # TownGeometry labels default toward -Y. This street wall looks north.
    obj.rotation_euler.z = math.pi
    obj.data.resolution_u = 4 if height >= .20 else 3
    obj.data.bevel_depth = 0
    obj.data.extrude = .007 if height >= .20 else .002
    return obj


def frame(part, glass, inside, opening, y, depth, frame_mat, metal, pane, backing, front=True):
    x0, x1, z0, z1 = opening.left, opening.right, opening.bottom, opening.top
    x, z = (x0 + x1) * .5, (z0 + z1) * .5
    w, h = x1 - x0, z1 - z0
    sign = 1 if front else -1
    for edge in (x0, x1):
        part.box((edge, y - sign * depth * .41, z), (.092, depth * 1.07, h + .10), frame_mat)
        part.box((edge, y + sign * .022, z), (.115, .075, h + .115), frame_mat)
    part.box((x, y - sign * .03, z1 + .023), (w + .15, .19, .085), frame_mat)
    if opening.use != "door":
        part.box((x, y - sign * .01, z0), (w + .19, .265, .073), frame_mat)
    inset = y - sign * depth
    for edge in (x0 + .046, x1 - .046):
        part.box((edge, inset, z), (.055, .073, h - .065), metal)
    for edge in (z0 + .043, z1 - .043):
        part.box((x, inset, edge), (w - .066, .071, .055), metal)
    if opening.use == "door":
        part.box((x, inset - sign * .022, z0 + .37), (w - .10, .08, .69), frame_mat)
        part.box((x, inset + sign * .07, z0 + 1.02), (w * .41, .052, .045), metal)
        part.box((x, y - sign * depth * .49, z0 + .016), (w + .09, depth + .13, .038), frame_mat)
        z0 += .77
    if opening.use in ("display", "upper"):
        part.box((x, inset + sign * .007, (z0 + z1) * .5), (.045, .069, z1 - z0 - .09), metal)
        if opening.use == "upper":
            part.box((x, inset, z0 + (z1 - z0) * .51), (w - .09, .063, .046), metal)
    center = inset + sign * .023
    # Planes keep transparent surfaces out of the opaque storefront mesh.
    corners = [(x0+.07, center, z0+.066), (x0+.07, center, z1-.07),
               (x1-.07, center, z1-.07), (x1-.07, center, z0+.066)]
    glass.panel(corners if front else list(reversed(corners)), pane)
    interior_depth = .94 if opening.use == "display" and front else .21
    inside.box((x, inset - sign * interior_depth, (z0 + z1) * .5), (w - .052, .12, z1 - z0 - .055), backing)
    if opening.use == "display" and front:
        inside.box((x, inset - .51, z0 + .026), (w - .04, 1.02, .045), backing)
        for edge in (x0 + .027, x1 - .027):
            inside.box((edge, inset - .49, z), (.052, .98, h - .04), backing)


def display_stock(display, shop, opening, y, shelf, parts):
    x0, x1 = opening.left + .20, opening.right - .20
    center = (x0 + x1) * .5
    y -= .42
    if shop.key in ("apothecary", "hardware"):
        for row in range(3):
            z = .76 + row * .43
            display.box((center, y-.09, z), (x1-x0, .35, .045), shelf)
            count = 8 if shop.key == "apothecary" else 6
            for i in range(count):
                x = x0 + (i + .5) * (x1 - x0) / count
                height = .14 + (i * 7 % 4) * .035
                mat = parts[(i + row) % len(parts)]
                if shop.key == "apothecary":
                    display.turned((x, y+.025, z+.024), [(.052, 0), (.052, height*.68), (.040, height*.83),
                                    (.026, height), (.031, height+.024)], mat, 9)
                else:
                    display.turned((x, y+.031, z+.024), [(.111, 0), (.112, height), (.113, height+.014)], mat, 9)
                    display.box((x, y+.145, z+height*.62), (.12, .013, .059), parts[1])
        if shop.key == "hardware":
            for i in range(3):
                x = center + (i - 1) * .37
                display.box((x, y+.13, .52), (.32, .29, .21), shelf)
                for k in (-1, 1):
                    display.box((x+k*.101, y+.285, .52), (.026, .022, .23), parts[0])
    elif shop.key == "trust":
        display.box((center, y-.02, .81), (x1-x0, .46, .26), shelf)
        for i in range(4):
            x = center + (i - 1.5) * .39
            display.box((x, y+.065, 1.012), (.24, .11, .105), parts[(i+1)%len(parts)])
            display.box((x, y+.12, 1.012), (.19, .012, .082), parts[1])
        for i in range(9):
            display.box((center, y-.33, 2.31-i*.086), (x1-x0, .081, .033), parts[1])
    else:
        for sign in (-1, 1):
            x = center + sign * (x1-x0)*.28
            display.box((x, y, .78), (.475, .49, .19), parts[0])
            display.box((x, y-.18, .99), (.48, .15, .37), parts[0])
            for side in (-1, 1):
                display.box((x+side*.21, y+.012, .91), (.075, .49, .14), shelf)
        display.turned((center, y+.08, .52), [(.17, 0), (.12, .04), (.055, .32), (.17, .35), (.17, .38)], shelf, 12)
        display.turned((center, y+.10, .9), [(.069, 0), (.073, .10), (.035, .18)], parts[1], 9)


def build_shop(export, palette, shop, brick, pane):
    key = "district.south." + shop.key
    x = shop.x
    left, right, rear = x-shop.width/2, x+shop.width/2, FRONT-shop.depth
    materials = lambda label, value, rough=.67, metal=0: palette.plain(shop.title + " " + label, value, rough, metal)
    face = materials("aged exterior finish", shop.face, .82)
    stone = materials("cut stone and sill", shop.trim, .77)
    accent = materials("window paint", shop.accent, .55)
    sign_material = materials("enameled fascia", tuple(c * .72 for c in shop.accent), .51, .14)
    metal = materials("door and glazing metalwork", (.117, .135, .117), .34, .52)
    copper = materials("formed awning metal", (.110, .218, .196) if shop.key in ("trust", "apothecary") else (.287, .186, .120), .5, .42)
    bright = materials("raised cream glyphs", (.876, .77, .562), .48, .17)
    inside = materials("shadowed display lining", tuple(c*.47 for c in shop.accent), .85)
    roofmat = materials("weathered standing seam roof", (.129, .125, .107), .88, .07)

    shell = Part(shop.title + " exterior shell and rooftop", key+".shell", 2.45)
    mill = Part(shop.title + " metal canopy and masonry trim", key+".trim", .86)
    glass = Part(shop.title + " recessed glazing", key+".glass", 1.09)
    stock = Part(shop.title + " display and service details", key+".display", .81)
    floor = Part(shop.title + " entrance apron", key+".threshold", .81)

    flat(shell, left, right, rear, FRONT, .007, .26, stone)
    flat(floor, left+.09, right-.09, FRONT-.034, -12.241, .023, .206, stone)
    # The finished front and rear walls own the join. Recess the ends and
    # exterior planes of the party walls into them so the faces cannot coincide.
    party_rear, party_front = rear+.21, FRONT-.22
    for edge in (left+.145, right-.145):
        shell.box((edge, (party_rear+party_front)*.5, (shop.height-.22)*.5),
                  (.26, party_front-party_rear, shop.height-.18), brick if shop.key != "elm_house" else face)
    fore = [Opening(left+.53, x-.89, .47, 2.30, "display"), Opening(x-.58, x+.58, .018, 2.47, "door"),
            Opening(x+.89, right-.53, .47, 2.30, "display")]
    rear_open = [Opening(x-.51, x+.51, .018, 2.26, "door"), Opening(x-shop.width*.38, x-shop.width*.21, 1.0, 2.10, "upper")]
    levels = [x-shop.width*.31, x, x+shop.width*.31] if shop.key != "hardware" else [x-shop.width*.22, x+shop.width*.22]
    base = 3.84 if shop.key != "hardware" else 3.49
    window_width = 1.04 if shop.key != "elm_house" else 1.37
    top = min(shop.height-1.0, base + (1.72 if shop.key != "hardware" else 1.25))
    upper = [Opening(i-window_width/2, i+window_width/2, base, top, "upper") for i in levels]
    rear_open += [Opening(x+u-.48, x+u+.48, base-.12, top-.07, "upper") for u in (-shop.width*.23, shop.width*.23)]
    add_face_grid(shell, left, right, FRONT-.12, 0, 3.18, .24, face, fore)
    add_face_grid(shell, left, right, FRONT-.12, 3.18, shop.height, .24,
                  brick if shop.key in ("trust", "hardware") else face, upper)
    add_face_grid(shell, left, right, rear+.115, 0, shop.height-.24, .23, brick, rear_open)
    for opening in fore+upper:
        frame(mill, glass, stock, opening, FRONT+.013, .27 if opening.use != "upper" else .22,
              stone if opening.use == "upper" or shop.key == "trust" else accent, metal, pane, inside)
        if opening.use == "display":
            display_stock(stock, shop, opening, FRONT-.27, accent, (face, bright, copper))
    for opening in rear_open:
        frame(mill, glass, stock, opening, rear-.012, .17, stone, metal, pane, roofmat, False)

    # Fascia and projecting awning repeat structural bays. The underside remains above the sidewalk.
    canopy_z = 2.75 if shop.key != "trust" else 2.97
    projection = 1.05 if shop.key in ("hardware", "apothecary") else .69
    a, b = left+.17, right-.17
    slab(mill, [(a, FRONT-.04, canopy_z+.17), (b, FRONT-.04, canopy_z+.17),
                (b, FRONT+projection, canopy_z), (a, FRONT+projection, canopy_z)], .078, copper, roofmat)
    mill.box((x, FRONT+projection+.014, canopy_z-.008), (b-a+.045, .068, .125), accent)
    for i in range(1, 14):
        at = a + (b-a)*i/14
        mill.tube([(at, FRONT+.024, canopy_z+.180), (at, FRONT+projection, canopy_z+.012)], .011, metal, 6)
    for i in (a+.35, x, b-.35):
        mill.tube([(i, FRONT+.065, canopy_z+.56), (i, FRONT+projection*.86, canopy_z+.044)], .018, metal, 7)
    mill.box((x, FRONT+.015, 3.32), (shop.width-.51, .105, .51), sign_material)
    for z in (.31, 3.075, 3.57, shop.height-.19):
        mill.box((x, FRONT+.065, z), (shop.width+.018, .18, .072), stone)
    for x_post in (left+.22, right-.22):
        mill.box((x_post, FRONT+.024, 1.42), (.223, .17, 2.77), stone if shop.key=="trust" else accent)
        mill.box((x_post, FRONT+.048, .18), (.275, .187, .31), stone)
    label(export, shop.title + " main sign lettering", key+".sign.name", shop.title.upper(),
          (x, FRONT+.083, 3.34), .354, shop.width-.97, bright, script=shop.key=="apothecary")
    label(export, shop.title + " shop trade", key+".sign.trade", shop.trade,
          (x, FRONT+.155, 2.61 if shop.key!="trust" else 2.76), .127, shop.width*.57, stone)
    label(export, shop.title + " street number", key+".sign.number", str(101 + SHOPS.index(shop)*4),
          (x, FRONT+.094, 2.53), .078, .34, bright)
    if shop.key in ("apothecary", "elm_house"):
        # The older street trees cover parts of the lower fascia from the crossing.
        # A high enamel plaque identifies these shops across the street.
        plaque_z = 6.42 if shop.key == "apothecary" else 6.04
        plaque_width = 4.87 if shop.key == "apothecary" else 3.14
        mill.box((x, FRONT+.035, plaque_z), (plaque_width, .075, .421), sign_material)
        for side in (-1,1):
            mill.box((x+side*(plaque_width*.5-.048), FRONT+.085, plaque_z), (.029, .031, .346), stone)
        label(export, shop.title + " upper enamel plate", key+".sign.upper", shop.title.upper(),
              (x, FRONT+.089, plaque_z), .251, plaque_width-.25, bright)

    roof_z = shop.height-.45
    flat(shell, left+.09, right-.09, rear+.09, FRONT-.09, roof_z, .19, roofmat)
    for xx in (left+.067, right-.067):
        shell.box((xx, (rear+FRONT)*.5, roof_z+.17), (.17, shop.depth-.04, .51), face)
    for yy in (rear+.045, FRONT+.012):
        shell.box((x, yy, roof_z+.23), (shop.width+.04, .182, .465), stone)
    for step, fraction in enumerate((.91, .73, .48)):
        extent = shop.width*fraction
        z = shop.height+.052+step*.145
        if shop.key in ("trust", "elm_house"):
            mill.box((x, FRONT-.02, z), (extent, .284, .143), brick if step < 2 else stone)
        elif shop.key == "apothecary":
            mill.box((x, FRONT+.011, shop.height + .036 - step*.085), (extent, .218+step*.053, .083), stone)
    if shop.key in ("apothecary", "trust"):
        for i in range(21):
            xx = left+.33 + (shop.width-.66)*i/20
            mill.box((xx, FRONT+.115, shop.height-.369), (.114, .156, .135), stone)
        for opening in upper:
            xx = (opening.left+opening.right)*.5
            z = opening.top+.035
            arc = [(xx+.59*math.cos(i*math.pi/12), FRONT+.076, z+.17*math.sin(i*math.pi/12)) for i in range(13)]
            mill.tube(arc, .047, stone, 7)
    elif shop.key == "hardware":
        for i in range(9):
            xx = left+.41 + (shop.width-.82)*i/8
            mill.box((xx, FRONT+.085, shop.height-.32), (.119, .176, .22), accent)
    else:
        for opening in upper:
            xx = (opening.left+opening.right)*.5
            mill.box((xx, FRONT+.196, opening.bottom-.092), (1.57, .51, .123), accent)
            mill.tube([(xx-.748, FRONT+.448, opening.bottom+.34), (xx+.748, FRONT+.448, opening.bottom+.34)], .024, metal, 6)
            for j in range(8):
                mill.box((xx-.68+.193*j, FRONT+.444, opening.bottom+.146), (.024, .025, .358), metal)

    for j, xx in enumerate((x-shop.width*.26, x+shop.width*.24)):
        yy = rear+1.2+j*1.56
        shell.box((xx, yy, roof_z+.26), (.49, .53, .69 if j==0 else .53), brick)
        shell.box((xx, yy, roof_z+.63 if j==0 else roof_z+.52), (.57, .61, .115), stone)
    mill.tube([(right-.40, rear-.11, roof_z), (right-.40, rear-.11, .43),
               (right-.40, rear-.245, .25)], .049, metal, 9)
    if shop.key == "trust":
        for side in (-1,1):
            xx=x+side*.73
            mill.turned((xx, FRONT+.14, .12), [(.136,0),(.134,.07),(.107,.13),(.091,2.43),(.145,2.52)], stone, 12)
        mill.tube([(x+.72*math.cos(i*math.pi/16), FRONT+.153, 2.35+.34*math.sin(i*math.pi/16)) for i in range(17)],
                  .075, stone, 9)

    finish(shell, export, bevel=.010)
    finish(mill, export, bevel=.007, segments=1, virtual=shop.key in ("apothecary", "trust"))
    finish(stock, export)
    finish(glass, export)
    finish(floor, export, bevel=.004)

    def wall(name, minimum, maximum):
        return {"name": name, "minXYZ": minimum, "maxXYZ": maximum}

    collision = [wall("Closed storefront", (left, FRONT-.28, 0), (right, FRONT+.025, 3.18)),
                 wall("Rear service wall", (left, rear, 0), (right, rear+.245, 3.18)),
                 wall("West party wall", (left, rear, 0), (left+.26, FRONT, 3.18)),
                 wall("East party wall", (right-.26, rear, 0), (right, FRONT, 3.18))]
    return {"name": shop.title, "period": shop.period, "keyPrefix": key, "footprintMinXY": [left, rear],
            "footprintMaxXY": [right, FRONT], "frontDoor": [x, FRONT, .023],
            "frontApron": {"minXY": [left+.09, FRONT-.034], "maxXY": [right-.09, -12.241], "top": .023},
            "awningMinimumClearance": round(canopy_z-.078-.023, 3), "walls": collision}


def build_tower(export, palette):
    x, y = -28.60, -16.0
    key = "district.south.water_tower"
    footing = palette.plain("Water utility dry concrete", (.471, .433, .345), .91)
    stub = palette.plain("Water tower oxide structural steel", (.351, .159, .099), .55, .46)
    iron = palette.plain("Water tower ladder iron", (.134, .147, .125), .43, .50)
    tin = palette.plain("Water tower old ivory enamel", (.621, .553, .412), .76, .16)
    shadow = palette.plain("Water tower aged cap seams", (.303, .318, .273), .64, .31)
    enamel = palette.plain("Water tower green name plate", (.089, .192, .150), .44, .35)
    mark = palette.plain("Water tower antique cream letters", (.840, .729, .513), .61)
    legs = Part("Four-leg riveted tower, bracing, ladder and pipe", key+".structure", 2.6)
    tank = Part("Cylindrical water tank with lid, rings, and access hatch", key+".tank", 1.4)
    flat(legs, x-2.45, x+2.45, y-2.45, y+2.45, -.051, .28, footing)
    corners = [(-1,-1), (1,-1), (1,1), (-1,1)]
    def leg_at(i, t):
        side, end = corners[i]
        bearing = 1.94 - .61 * t
        return x + side*bearing, y + end*bearing, .11 + 8.06*t
    for i in range(4):
        a = leg_at(i, 0)
        legs.box((a[0], a[1], .061), (.57, .57, .226), footing)
        legs.tube([a, leg_at(i,1)], .105, stub, 8)
        side = (i+1)%4
        for t0, t1 in [(0.09,.36),(.36,.67),(.67,.96)]:
            legs.tube([leg_at(i,t0),leg_at(side,t1)], .038, stub, 6)
            legs.tube([leg_at(side,t0),leg_at(i,t1)], .038, stub, 6)
            legs.tube([leg_at(i,t1),leg_at(side,t1)], .055, iron, 7)
    tank.turned((x,y,0), [(1.47,7.59),(1.86,7.74),(2.12,8.08),(2.16,8.27),(2.16,10.76),
                         (2.22,10.79),(2.22,10.88),(2.05,10.95),(.35,11.76),(.073,11.80)], tin, 40)
    for z,r in ((8.24,2.179),(8.84,2.174),(10.14,2.174),(10.77,2.195)):
        tank.turned((x,y,0), [(r-.019,z-.025),(r,z-.025),(r,z+.025),(r-.019,z+.025)], shadow, 40)
    tank.turned((x,y,0),[(.16,11.71),(.162,11.96),(.221,11.97),(.158,12.06)],shadow,16)
    for i in range(20):
        angle=2*math.pi*i/20
        c,s=math.cos(angle),math.sin(angle)
        tank.tube([(x+2.13*c,y+2.13*s,10.94),(x+.31*c,y+.31*s,11.778)], .018, shadow, 5)
    for sign in (-1,1):
        legs.tube([(x+1.31+.182*sign, y+1.50, .18),(x+1.31+.182*sign, y+1.52,8.63)], .025, iron, 8)
    for i in range(30):
        zz=.31+i*.278
        legs.tube([(x+1.13,y+1.52,zz),(x+1.49,y+1.52,zz)], .015, iron, 5)
    legs.tube([(x-.53,y-.18,.13),(x-.53,y-.18,7.29),(x-.31,y-.18,7.69),(x,y-.18,7.95)], .079, shadow, 10)
    tank.box((x,y+2.192,9.47),(3.15,.184,.68),enamel)
    for sign in (-1,1):
        tank.box((x+sign*1.242,y+1.982,9.47),(.105,.43,.632),shadow)
    label(export,"Alder Creek water tank name",key+".name","ALDER CREEK",(x,y+2.30,9.49),.408,2.87,mark)
    finish(legs, export)
    finish(tank, export, bevel=.003)
    return {"keyPrefix": key,"anchor": [x,y,0],"height":12.06,
            "walls":[{"name":"Water utility footing","minXYZ":[x-2.45,y-2.45,-.29],"maxXYZ":[x+2.45,y+2.45,.13]}]}


def build(export, palette):
    brick = palette.surface("Fired foothill brick", "brick", 93, 2048, virtual=True)
    pane = palette.thin_glass()
    shops = [build_shop(export, palette, shop, brick, pane) for shop in SHOPS]
    joints = Part("Inset party-wall masonry reveals", "district.south.party_wall_reveals", 1.2)
    grout = palette.plain("South district soot and mortar", (.261, .203, .147), .88)
    intervals = [(shops[0]["footprintMaxXY"][0], shops[1]["footprintMinXY"][0], 5.40),
                 (shops[1]["footprintMaxXY"][0], -6.0, 6.65),
                 (6.0, shops[2]["footprintMinXY"][0], 6.82),
                 (shops[2]["footprintMaxXY"][0], shops[3]["footprintMinXY"][0], 6.05)]
    for left, right, height in intervals:
        joints.box(((left+right)*.5, FRONT-.42, height*.5), (right-left+.025, .39, height), grout)
        joints.box(((left+right)*.5, FRONT-.394, height), (right-left+.040, .46, .095), grout)
    finish(joints, export)
    tower = build_tower(export, palette)
    return {"source": "StreetNeighbours", "exportCollection": export.name, "origin": [0,0,0],
            "coordinateSystem": "Blender world metres, +Z up, front +Y. Ant XYZ=(Y,X,Z).",
            "frontY": FRONT, "baseZ": 0, "shops": shops, "landmark": tower,
            "partyWallClosures": [{"minXYZ": [left, FRONT-.62, 0], "maxXYZ": [right, FRONT-.21, 3.18]}
                                  for left, right, _ in intervals]}
