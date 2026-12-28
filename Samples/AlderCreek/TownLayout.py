"""Author the persistent town and its additive neighborhoods with AntEditor scene commands."""

import json
import math
from pathlib import Path

from TownTerrain import CEDAR_HEIGHTS, FOOTHILLS


PERIMETER_LABEL = "Foothill world boundary"


def ant(point):
    x, y, z = point
    return [y, x, z]


def orientation(direction):
    x, y, z = direction
    yaw = math.atan2(y, x) / 2
    pitch = -math.atan2(z, math.hypot(x, y)) / 2
    return [-math.sin(yaw) * math.sin(pitch), math.cos(yaw) * math.sin(pitch),
            math.sin(yaw) * math.cos(pitch), math.cos(yaw) * math.cos(pitch)]


def route_key(frame, eye, target):
    facing = ant(tuple(t - p for t, p in zip(target, eye)))
    # Ant cameras look along their local +Z. At zero gameplay yaw their local
    # right/up/forward axes map to world +Y/+Z/+X (the same basis as GameplaySession).
    x, y, z, w = orientation(facing)
    camera = [(w + x + y - z) * .5, (w - x + y + z) * .5, (w + x - y + z) * .5, (w - x - y - z) * .5]
    return {"Frame": frame, "Position": ant(eye), "Rotation": camera}


class Scene:
    def __init__(self):
        self.commands = []
        self.aliases = {}

    def add(self, op, **fields):
        self.commands.append({"op": op, **fields})

    def actor(self, label, position=(0, 0, 0)):
        alias = "a" + str(len(self.commands))
        self.aliases[label] = len(self.commands)
        self.add("create-actor", label=label, **{"as": alias})
        owner = "$" + alias
        if tuple(position) != (0, 0, 0):
            self.add("set-transform", target=owner, value={"location": ant(position)})
        return owner

    def component(self, owner, kind):
        alias = "c" + str(len(self.commands))
        self.add("add-component", target=owner, type=kind, **{"as": alias})
        return "$" + alias

    def props(self, component, **fields):
        for name, value in fields.items():
            self.add("set-property", target=component, name=name, value=value)

    def managed(self, owner, kind, **fields):
        alias = "m" + str(len(self.commands))
        self.add("add-managed-component", target=owner, type=kind, **{"as": alias})
        for key, value in fields.items():
            self.add("set-managed-field", target="$" + alias, field=key, value=value)

    def meshes(self, owner, assets, include=lambda _: True):
        rows = [a for a in assets if a["Type"] == "StaticMesh" and include(a["Key"])]
        if not rows:
            raise ValueError("Empty authored mesh selection for " + owner)
        for row in sorted(rows, key=lambda item: item["Key"]):
            self.props(self.component(owner, "StaticMeshComponent"), StaticMesh=row["AssetPath"])

    def box(self, owner, center, size, kind=1):
        self.props(self.component(owner, "BoxColliderComponent"), Kind=kind,
                   Center=ant(center), HalfExtents=[v / 2 for v in ant(size)])

    def terrain(self, owner, source):
        self.props(self.component(owner, "HeightfieldColliderComponent"), Heightfield=source.asset_path)

    def slab(self, owner, minxy, maxxy, top):
        a, b = minxy
        c, d = maxxy
        self.box(owner, ((a + c) / 2, (b + d) / 2, top - .12), (c - a, d - b, .24))

    def ramp(self, owner, start, end, width, thickness):
        a, b = ant(start), ant(end)
        forward = [v - u for u, v in zip(a, b)]
        hor = math.hypot(*forward[:2])
        length = math.hypot(*forward)
        normal = [-forward[0] * forward[2] / (length * hor), -forward[1] * forward[2] / (length * hor), hor / length]
        center = [(u + v) / 2 - n * thickness / 2 for u, v, n in zip(a, b, normal)]
        col = self.component(owner, "BoxColliderComponent")
        self.props(col, Kind=1, HalfExtents=[length / 2, width / 2, thickness / 2],
                   RelativeTransform={"location": center, "rotation": orientation(forward), "scale": [1, 1, 1]})

    def light(self, owner, local, color, power, radius, pendant=False, *, emitter, length=0., across=False):
        light = self.component(owner, "SpotLightComponent" if pendant else "PointLightComponent")
        rotation = [0, 0, 0, 1]
        if pendant:
            # A rolled metal shade has no direct upward emission. Rotate local +X to -Z.
            # On a horizontal storefront rotate the lamp to run east-west (Ant +Y).
            rotation = [-.5, .5, .5, .5] if across else [0, 2**-.5, 0, 2**-.5]
            self.props(light, InnerConeAngle=52.0, OuterConeAngle=86.0)
            if length>0:
                self.props(light, SourceLength=length)
        self.props(light, Color=[*color, 1], Intensity=power, Range=radius, SourceRadius=emitter,
                   RelativeTransform={"location": ant(local), "rotation": rotation, "scale": [1, 1, 1]})


def cinema_interior(key):
    return key.split(":")[-1] in ("orpheum.lobby", "orpheum.ticket")


def diner_interior(key):
    return key.split(":")[-1].startswith(("redbird.booths", "redbird.tables", "redbird.counter",
                                        "redbird.bar", "redbird.menu", "redbird.panorama"))


def public_collision(scene, owner, layout):
    for piece in layout["collision"]:
        if "steps" in piece:
            left, low = piece["minXY"]
            right, high = piece["maxXY"]
            count = piece["steps"]
            for i in range(count):
                scene.slab(owner, (left + (right - left) * i / count, low), (left + (right - left) * (i + 1) / count, high),
                           piece["bottom"] + (i + 1) * (piece["top"] - piece["bottom"]) / count)
        elif "surfaceProfileYZ" in piece:
            middle = (piece["minX"] + piece["maxX"]) / 2
            profile = piece["surfaceProfileYZ"]
            for first, last in zip(profile, profile[1:]):
                scene.ramp(owner, (middle, *first), (middle, *last), piece["maxX"] - piece["minX"], .22)
        elif "start" in piece:
            scene.ramp(owner, piece["start"], piece["end"], piece["width"], piece["thickness"])
        elif "minXY" in piece:
            scene.slab(owner, piece["minXY"], piece["maxXY"], piece["top"])
        else:
            raise ValueError("Unknown road collider " + repr(piece))
    for obstruction in layout["blockers"]:
        if "minXYZ" in obstruction:
            bounds_box(scene, owner, obstruction)
        else:
            x, y = obstruction["centerXY"]
            r = obstruction["radius"]
            h = obstruction["height"]
            scene.box(owner, (x, y, obstruction["base"] + h / 2), (2 * r, 2 * r, h))
    for guard in layout["guards"]:
        guard_boxes(scene, owner, guard["centerline"], guard["width"], guard["height"])


def bounds_box(scene, owner, box):
    a, b = box["minXYZ"], box["maxXYZ"]
    scene.box(owner, [(p + q) / 2 for p, q in zip(a, b)], [q - p for p, q in zip(a, b)])


def terrain_perimeter(scene, owner, boxes):
    for center, half in boxes:
        scene.props(scene.component(owner, "BoxColliderComponent"), Kind=1, Center=center, HalfExtents=half)


def guard_boxes(scene, owner, points, width, height):
    for left, right in zip(points, points[1:]):
        start = tuple(left[:2]) + (left[2] + height,)
        end = tuple(right[:2]) + (right[2] + height,)
        scene.ramp(owner, start, end, width, height)


def building_collision(scene, owner, which):
    if which == "Orpheum":
        scene.slab(owner, (-6, 0), (6, 10), 0)
        for x in (-5.90, 5.90):
            scene.box(owner, (x, 5, 3.95), (.20, 10, 7.9))
        for x in (-5.25, 5.25, -3.83, 3.83):
            scene.box(owner, (x, .15, 1.78), (1.38, .4, 3.56))
        for x, w in ((-3.40, 5.20), (3.65, 4.70)):
            scene.box(owner, (x, 9.88, 2.5), (w, .24, 5))
        for x in (-4.28, 0, 4.28):
            scene.box(owner, (x, 8.25, 1.18), (2.85, .2, 2.36))
    elif which == "Redbird":
        scene.slab(owner, (-5.4, 0), (5.4, 8), 0)
        for x in (-5.31, 5.31):
            scene.box(owner, (x, 4, 1.78), (.18, 8, 3.56))
        for x in (-3.04, 3.04):
            scene.box(owner, (x, .08, 1.2), (4.70, .20, 2.4))
        for x, w in ((-1.91, 6.97), (4.24, 2.30)):
            scene.box(owner, (x, 7.92, 1.79), (w, .16, 3.58))
    elif which == "Printworks":
        scene.slab(owner, (-3.9, 0), (3.9, 6.6), 0)
        for x in (-3.8, 3.8):
            scene.box(owner, (x, 3.3, 2.5), (.2, 6.6, 5))
        for x in (-2.14, 2.14):
            scene.box(owner, (x, .06, 1.18), (2.78, .22, 2.36))
        for x, w in ((-2.38, 3.04), (2.72, 2.36)):
            scene.box(owner, (x, 6.5, 1.15), (w, .2, 2.3))


def resident(scene, assets, name, location, clip, vector, heading, phase, greeting, work_turn=0):
    owner = scene.actor(name, location)
    scene.meshes(owner, assets[name])
    scene.box(owner, (0, 0, .98), (.68, .60, 1.58), kind=4)
    scene.managed(owner, "alder.resident", name=name, work=clip, greeting=greeting,
                  walkX=vector[1], walkY=vector[0], heading=heading, phase=phase, workTurn=work_turn)


def door(scene, assets, label, hinge, closed):
    leaf = scene.actor(label, hinge)
    scene.add("set-transform", target=leaf, value={"location": ant(hinge),
              "rotation": [0, 0, math.sin(math.radians(closed) / 2), math.cos(math.radians(closed) / 2)]})
    scene.meshes(leaf, assets["EntryDoor"])
    scene.box(leaf, (.66, 0, 1.15), (1.32, .08, 2.30))
    scene.box(leaf, (.73, 0, 1.19), (1.20, .30, 1.85), kind=4)
    scene.managed(leaf, "alder.door", closed=closed, travel=-94.)


def marigold_entrance(scene, assets):
    door(scene, assets, "Marigold front door", (-1.10, .097, .029), 0)


def south_frontage(scene, assets, frontage):
    shops = scene.actor("South shops and foothill water tower")
    scene.meshes(shops, assets["StreetNeighbours"])
    for store in frontage["shops"]:
        for wall in store["walls"]:
            bounds_box(scene, shops, wall)
        apron = store["frontApron"]
        scene.slab(shops, apron["minXY"], apron["maxXY"], apron["top"])
    for wall in [*frontage["partyWallClosures"], *frontage["landmark"]["walls"]]:
        bounds_box(scene, shops, wall)


AWNING_LAMPS = (-2.26, 1.44, 3.96, 7.31)
COFFEE_STATION = ((-.591, 7.407, .46), (3.58, .708, .93))


def south_fixtures():
    """Shop case diffusers and the two projecting sign lights above each canopy."""
    for x, width, tint in ((-19.15, 7.40, (1, .787, .57)), (-10.85, 8.90, (.897, 1, .894)),
                           (10.72, 8.80, (1, .848, .636)), (19.35, 8.18, (1, .667, .407))):
        for side in (-1, 1):
            lamp = x + side * width * .25
            yield ((lamp + side * .18, -12.887, 2.111), tint, 3.87, 2.93), .084, (width * .5 - 1.624) * .82
            if x < 0:
                for z in (1.106, 1.536):
                    yield ((lamp + side * .18, -12.951, z), tint, .254, 1.346), .052, (width * .5 - 2.026) * .91
            yield ((lamp, -11.864, 3.572), (1, .767, .451), 5.42, 3.76), .112, 0.


def market_lights():
    # Under-awning pools are the only sources close to the glass. The five
    # streetlights are centred underneath the opal globes, out over the curb.
    for x in (-18.4, -7.9, 7.48, 19.9, 29.4):
        yield (x, -3.15, 3.035), (1, .79, .57), 21 if x == -7.9 else 14, 5.65
    for x in (-21.65, -17.6, -2.26, 1.44, 3.96, 7.31, 22.91, 27.22, 31.50):
        if x in AWNING_LAMPS:
            yield (x, -.50, 2.127), (1, .748, .475), 2.47, 3.01
        else:
            yield (x, -.50, 2.19), (1, .69, .392), 4.7, 3.24
    yield (18.14, -1.11, 4.65), (1, .218, .054), 4.85, 3.52


def lobby_lights():
    # Across the ticket counter, right aisle and the brass lettering at the back.
    yield (0, 2.80, 3.14), (1, .77, .52), 24, 5.0
    yield (2.89, 4.62, 2.85), (1, .82, .64), 21, 5.35
    yield (-.71, 6.70, 3.16), (1, .72, .48), 27, 5.5


CEDAR_ROWS = (
    ((-27.85, 6.93, 10.12), (-26.1, 8.85, 8.48), (-5.08, 18.87, 7.22),
     (-4.03, 16.52, 5.351), (-1.22, 19.48, 9.34)),
    ((36.386, 3.97, 11.42), (34.935, 6.53, 8.767), (38.83, 3.67, 12.58),
     (38.366, -16.4, 9.791), (39.88, -13.935, 13.31)),
    ((-32.52, -16.1, 11.402), (-37.841, -14.85, 14.621), (-36.99, 1.881, 12.843), (-39.5, 5.082, 16.59)),
)


def cedar_stems():
    # All trunks are within or adjacent to the level strip around the town.
    for row in CEDAR_ROWS:
        for x, y, height in row:
            radius = height * .016
            yield (x, y, 1.18), (2*radius, 2*radius, 3.16)


def shop_lights():
    # The lights live behind the case, below the frosted pendants.
    for x, width in ((-.44, 6.32), (5.63, 5.78)):
        for bay in (-1, 0, 1):
            yield (x + bay * width / 3, 1.97, 2.069), (1, .721, .457), 7.85, 3.47


def lane_lights():
    # Lamp arms cantilever out over the delivery lane, on the permanent utility poles.
    for x in (-15.61, -4.10, 8.17, 21.64):
        yield (x, 10.88, 3.16), (1, .748, .462), 19, 6.88
    for x, y in ((-20.27, 12.58), (-9.59, 17.88), (6.81, 16.54), (-31.63, -.55), (45.55, -2.82)):
        yield (x, y - .76, 3.28), (1, .704, .385), 15, 5.36
    # A shallow display light tucked under the print shop's striped awning.
    yield (-9.03, -.86, 2.41), (1, .824, .66), 4.15, 3.79


def porch_lights():
    for x, y, z in ((-5.64, 2.55, .32), (5.73, 1.18, .43), (-6.20, 16.35, 1.58), (9.40, 30.10, 1.88)):
        for side in (-1, 1):
            yield (x + side * .849, y - .355, z + 1.742), (1, .62, .265), 3.72, 4.58


def booth_lights():
    for y in (1.60, 4.10, 6.60):
        yield (-3.77, y, 2.36), (1, .747, .513), 12.9, 4.13
        yield (2.17, y, 2.36), (1, .85, .687), 10.85, 4.27
    # The diffuser under the first syrup shelf lights the worktop separately.
    # Keep each centre below the metal return so the rail cannot shadow its own emitter.
    for y in (2.06, 4.03, 5.93):
        yield (4.735, y, 1.856), (1, .914, .799), 1.74, 2.34
    # Two daylight tubes behind the window valance and a brass picture lamp.
    yield (-2.347,.434,2.39), (.883,.947,1), 7.9, 4.61
    yield (2.347,.434,2.39), (.883,.947,1), 5.72, 4.53
    yield (-1.764,7.414,2.738), (1,.816,.597), 1.74, 2.64
    for y in (1.58, 4.08, 6.58):
        yield (-4.874, y, 3.018), (1, .799, .526), 3.61, 2.86


def aisle_lights():
    for x in (-2.65, 2.65):
        yield (x, -11.25, 3.18), (1, .81, .62), 19.0, 6.15
    for y in (1.58, 4.50):
        yield (13.68, y, 2.48), (1, .913, .842), 6.45, 5.3
    # Each lens represents seven small bulbs on the Redbird soffit. The
    # diffuser below the rim illuminates the sidewalk, clear of the fixture.
    for offset in (-3.984, -1.604, 1.604, 3.984):
        yield (14 + offset, -.417, 2.372), (1, .746, .46), .84, 3.26


def practicals(scene):
    fixtures = scene.actor("Marquee lamps and Redbird aisle pendants")
    for light in aisle_lights():
        y = light[0][1]
        # The two bulb arrays on the projecting marquee face the pavement.
        scene.light(fixtures, *light, pendant=True, emitter=.196 if y > 0 else .285 if y > -1.0 else .188,
                    length=3.34 if y < -1.0 else 0., across=y < -1.0)


def shell(scene, assets, roads, frontage, perimeter):
    player = scene.actor("Town player", (3.30, -11.85, .03))
    camera = scene.actor("Town camera", (3.30, -11.85, 1.63))
    opening = route_key(1, (3.30, -11.85, 1.63), (14, 0, 2.10))
    scene.add("set-transform", target=camera, value={"location": opening["Position"], "rotation": opening["Rotation"]})
    scene.props(scene.component(camera, "CameraComponent"), FieldOfViewYDegrees=62)
    scene.managed(player, "alder.clock")
    sun = scene.component(scene.actor("Foothill sun"), "DirectionalLightComponent")
    scene.props(sun, Intensity=3.1, CastShadows=True, ShadowResolution=2048)
    sky = scene.component(scene.actor("Valley sky"), "SkyLightComponent")
    scene.props(sky, SkyColor=[.57, .74, .94, 1], GroundColor=[.27, .21, .15, 1], Intensity=.55,
                Environment="asset://Game/Environment/ValleySky.anttex")
    realm = scene.actor("Main Street, plaza and delivery lane")
    scene.meshes(realm, assets["Harvest"], lambda key: key.startswith("mesh:harvest.street."))
    scene.meshes(realm, assets["ShopGoods"])
    scene.meshes(realm, assets["Canopy"], lambda key: not key.startswith("mesh:silver.garden."))
    for light in shop_lights():
        scene.light(realm, *light, pendant=True, emitter=.179)
    for light, radius, length in south_fixtures():
        scene.light(realm, *light, pendant=True, emitter=radius, length=length, across=length>0)
    for position, size in cedar_stems():
        scene.box(realm, position, size)
    for light in lane_lights():
        scene.light(realm, *light, emitter=.067 if light[0][2] < 3 else .112)
    route = Path(__file__).resolve().parent / "SourceArt/Districts/Harvest.route.json"
    for center, size in json.loads(route.read_bytes())["boxes"]:
        scene.box(realm, center, size)
    from StreetPaving import assemble
    scene.meshes(realm, assets["PublicRealm"],lambda k:k not in ("mesh:district.street.asphalt","mesh:district.street.sidewalk"))
    assemble(scene, realm, assets)
    scene.terrain(realm, FOOTHILLS)
    public_collision(scene, realm, roads)
    market = scene.actor("Market Row and valley approaches")
    scene.meshes(market, assets["MainStreet"])
    survey = Path(__file__).resolve().parent / "SourceArt/Districts/MainStreet.route.json"
    for center, size in json.loads(survey.read_bytes())["boxes"]:
        scene.box(market, center, size)
    marigold_entrance(scene, assets)
    for light in market_lights():
        x, y, z = light[0]
        shaded = x in AWNING_LAMPS and y == -.5
        scene.light(market, *light, pendant=shaded, emitter=.132 if shaded else (.163 if 3 < z < 4 else .064))
    terrain_perimeter(scene, scene.actor(PERIMETER_LABEL), perimeter)
    south_frontage(scene, assets, frontage)
    practicals(scene)
    for name, x, interior in (("Orpheum", 0, cinema_interior), ("Redbird", 14, diner_interior),
                            ("Printworks", -11, lambda key: key.endswith(("printworks.gate", "printworks.display")))):
        position = (x, -12.45 if name == "Orpheum" else 0, 0)
        facade = scene.actor(name + " exterior", position)
        if name == "Orpheum":
            scene.add("set-transform", target=facade, value={"location": ant(position), "rotation": [0, 0, 1, 0]})
        scene.meshes(facade, assets[name], lambda key: not interior(key) and
                     not key.startswith("mesh:orpheum.theatre."))
        if name == "Orpheum":
            scene.meshes(facade, assets["OrpheumRelief"])
            scene.meshes(facade, assets["OrpheumCrest"])
        building_collision(scene, facade, name)
    for i, x in enumerate((-4.8, 4.8, -14.5, 18.6)):
        pos = (x, -12.21 if i < 2 else -.24, 2.55)
        wall = scene.actor("Opal wall light " + str(i + 1), pos)
        if i < 2:
            scene.add("set-transform", target=wall, value={"location": ant(pos), "rotation": [0, 0, 1, 0]})
        scene.meshes(wall, assets["StreetLamp"])
        scene.light(wall, (0, -.30, .13), (1, .65, .31), 10, 4.2, emitter=.119)
    # The bound player walks between streamed neighborhoods; the permanent pavement supports
    # its capsule while a new region is still loading in the background.


def theatre(scene, assets):
    for piece in ("case", "rail", "moon", "flock"):
        point = (0, -19.53, 0)
        owner = scene.actor("Night Train " + piece, point)
        scene.add("set-transform", target=owner, value={"location": ant(point), "rotation": [0, 0, 1, 0]})
        scene.meshes(owner, assets["Orpheum"], lambda key: key == "mesh:orpheum.theatre." + piece)
        if piece == "case":
            scene.box(owner, (0, .084, 1.23), (2.416, .641, 2.48))
            scene.box(owner, (0, -.301, 1.254), (2.448, .138, 1.847), kind=4)
            scene.managed(owner, "alder.show")
        else:
            scene.managed(owner, "alder.automaton", part=piece)


def plaza(scene, assets):
    theatre(scene, assets)
    lobby = scene.actor("Orpheum ticket lobby", (0, -12.45, 0))
    scene.add("set-transform", target=lobby, value={"location": ant((0, -12.45, 0)), "rotation": [0, 0, 1, 0]})
    scene.meshes(lobby, assets["Orpheum"], cinema_interior)
    scene.meshes(lobby, assets["Dressing"], lambda key: key.startswith("mesh:room.orpheum."))
    scene.meshes(lobby, assets["Harvest"], lambda key: key.startswith("mesh:harvest.cinema."))
    scene.box(lobby, (0, 1.77, .57), (2.04, 1.97, 1.14))
    for light in lobby_lights():
        scene.light(lobby, *light, emitter=.175)
    for i, x in enumerate((-2.79, 1.46)):
        door(scene, assets, "Orpheum entrance " + str(i + 1), (-x, -12.55, 0), 180)
    shop = scene.actor("Creekside print displays", (-11, 0, 0))
    scene.meshes(shop, assets["Printworks"], lambda k: k.endswith(("printworks.gate", "printworks.display")))
    scene.box(shop, (-1.84, 7.06, 1.0), (3.65, .07, 2.0))
    for x in (-2.10, 2.10):
        scene.box(shop, (x, 1.35, .61), (2.71, .82, 1.22))
    resident(scene, assets, "Tess", (-2.35, -13.45, .015), "Welcome", (0, -2.1), 176, 6.0,
             "Doors open at seven. There's a seat in the balcony if you like.")
    resident(scene, assets, "June", (-7.2, -.64, .03), "FramePhotograph", (-2.4, 0), 0, 7.5,
             "The light catches the brass for about five minutes. Look up.")


def diner_booth(scene):
    eye = scene.actor("Redbird window booth", (-3.204, 4.783, 1.323))
    # Reachable brass end cap from the aisle, and the place setting from
    # the seated eye. Both operate the same persisted occupancy.
    scene.box(eye, (.672, .074, -.207), (.176, .374, .312), kind=4)
    scene.box(eye, (.273, -.565, -.328), (.432, .447, .252), kind=4)
    scene.managed(eye, "alder.booth")


def diner(scene, assets):
    owner = scene.actor("Redbird counter and dining room")
    scene.meshes(owner, assets["Redbird"], diner_interior)
    scene.meshes(owner, assets["Dressing"], lambda key: key.startswith("mesh:room.redbird."))
    scene.meshes(owner, assets["Harvest"], lambda key: key.startswith("mesh:harvest.cafe."))
    scene.meshes(owner, assets["FountainGoods"])
    door(scene, assets, "Redbird front door", (-.66, .03, 0), 0)
    door(scene, assets, "Redbird delivery door", (1.61, 7.92, 0), 0)
    for bay in (1.60, 4.10, 6.60):
        for side in (-1, 1):
            scene.box(owner, (-3.77, bay + side * .77, .32), (2.35, .70, .64))
            scene.box(owner, (-3.77, bay + side * 1.022, .91), (2.35, .262, .82))
        scene.box(owner, (-3.77, bay, .78), (2.19, .80, .12))
    scene.box(owner, (3.22, 4.12, .55), (1.45, 5.78, 1.10))
    scene.box(owner, (4.79, 4.30, .49), (.72, 6.10, .98))
    scene.box(owner, *COFFEE_STATION)
    for i in range(5):
        # Redbird fixed plinths, centred on the printed settings. Include the return backs.
        scene.box(owner, (2.09, 1.94 + i * 1.03, .54), (.54, .54, 1.08))
    for light in booth_lights():
        x, y, _ = light[0]
        if x < -4.:
            emitter, length = .059, .753
        elif x > 4.:
            emitter, length = .069, 1.83
        elif y < 1.:
            emitter, length = .205, 1.404
        elif y > 7.:
            emitter, length = .092, 2.278
        else:
            emitter, length = .2, 0.
        scene.light(owner, *light, pendant=True, emitter=emitter, length=length, across=length>0 and abs(x)<4.)
    diner_booth(scene)
    resident(scene, assets, "Nora", (-.82, 2.40, .0), "ServeTray", (-1.515, 1.7), 18, 5.9,
             "Coffee's fresh. Save a little room for the cherry pie.", work_turn=72)


def tree_collision(scene, owner, travel):
    for tree in travel.get("trunks", ()):
        x, y, z = tree["at"]
        diameter = tree["diameter"]
        # Extend below the uphill lip so the trunk blocks both approaches.
        scene.box(owner, (x, y, z + 1.06), (diameter, diameter, 2.68))


def heights(scene, assets, hills):
    owner = scene.actor("Cedar Heights and the rooftop overlook")
    scene.meshes(owner, assets["Hillside"])
    scene.meshes(owner, assets["Harvest"], lambda key: key.startswith("mesh:harvest.garden."))
    scene.meshes(owner, assets["Canopy"], lambda key: key.startswith("mesh:silver.garden."))
    for light in porch_lights():
        scene.light(owner, *light, emitter=.065)
    scene.terrain(owner, CEDAR_HEIGHTS)
    travel = hills["collision"]
    tree_collision(scene, owner, travel)
    for ramp in travel["ramps"]:
        scene.ramp(owner, ramp["start"], ramp["end"], travel["rampWidth"], travel["rampThickness"])
    for slab in [*travel["landings"], travel["roofDeck"]]:
        scene.slab(owner, slab["minXY"], slab["maxXY"], slab["top"])
    for guard in travel["guards"]:
        guard_boxes(scene, owner, guard["centerline"], guard["width"], guard["height"])
    for wall in travel["retainingWalls"]:
        top = wall["topCenterline"]
        for i, (start, end) in enumerate(zip(top, top[1:])):
            height = max(.025, (start[2] + end[2] - wall["bottomZ"][i] - wall["bottomZ"][i + 1]) / 2)
            scene.ramp(owner, start, end, wall["width"], height)
    for house in hills["homes"]:
        for wall in house["shellWalls"]:
            bounds_box(scene, owner, wall)
        for porch in house["porches"]:
            scene.slab(owner, porch["minXY"], porch["maxXY"], porch["floor"])
            for rail in porch["rails"]:
                guard_boxes(scene, owner, rail, .085, .90)
    register = scene.actor("Lookout guest book", (10.42, 32.30, 4.60))
    scene.meshes(register, assets["GuestBook"])
    scene.box(register, (0, 0, .48), (.82, .61, .96))
    scene.box(register, (0, 0, 1.05), (.81, .60, .18), kind=4)
    scene.managed(register, "alder.register")
