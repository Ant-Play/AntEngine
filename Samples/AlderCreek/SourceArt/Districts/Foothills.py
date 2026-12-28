"""Distant Sierra foothill shapes around the town's open valley."""

import math
import random

import bpy
import numpy as np

from DistrictGeometry import collection
from TownGeometry import Part
from TownMaterials import png, tile_noise


BOUNDS = (-188, 204, -162, 210)
TOWN_CLEARANCE = (-27, 50, -27, 55)
FOOTHILLS = (
    (-68, -18, 14, 15, 28), (-88, -56, 21, 21, 23), (-98, 21, 24, 24, 25),
    (-73, 53, 15, 16, 22), (-125, 76, 28, 27, 24), (-127, -68, 32, 27, 32),
    (-25, -64, 11, 26, 14), (13, -78, 24, 24, 19), (59, -71, 18, 24, 20),
    (-40, -118, 27, 25, 24), (55, -126, 34, 35, 23), (116, -92, 31, 27, 24),
    (74, -11, 14, 13, 26), (100, 19, 18, 18, 27), (88, 68, 18, 12, 26),
    (131, 57, 32, 24, 24), (155, 15, 33, 27, 22), (155, 102, 29, 24, 18),
    (-54, 93, 15, 22, 18), (-9, 98, 17, 21, 22), (45, 104, 23, 19, 22),
    (-52, 154, 32, 33, 26), (9, 171, 29, 25, 27), (79, 153, 33, 26, 27),
)


def grade(x, y):
    inner_x0, inner_x1, inner_y0, inner_y1 = TOWN_CLEARANCE
    distance = np.hypot(np.maximum(0, np.maximum(inner_x0 - x, x - inner_x1)),
                        np.maximum(0, np.maximum(inner_y0 - y, y - inner_y1)))
    t = np.clip(distance / 41, 0, 1)
    gate = t * t * (3 - 2 * t)
    widths = np.zeros_like(x, dtype=float)
    blend = np.zeros_like(x, dtype=float)
    for cx, cy, height, sx, sy in FOOTHILLS:
        broad = np.exp(-.5 * ((x - cx) / sx) ** 2 - .5 * ((y - cy) / sy) ** 2)
        widths += broad ** 3 * height ** 3
        blend += broad
    primary = widths ** (1 / 3)
    broken_ridge = (np.sin(x * .12 + y * .084) * np.sin(x * .073 - y * .109) * 1.9 +
                    np.sin(x * .196 + y * .177) * .38 + np.sin(y * .218 - x * .111) * .47)
    higher = np.clip(primary / 21, .0, 1.25)
    return -.24 + gate * (primary + broken_ridge * higher + np.minimum(blend, 1.8) * 1.25)


def ground_material(palette):
    material = palette.plain("Foothill vegetation and dry grass", (.31, .31, .166), .96)
    path = palette.cache / "district-foothills-ground-v3.png"
    if not path.is_file():
        size = 2048
        x0, x1, y0, y1 = BOUNDS
        x, y = np.meshgrid(np.linspace(x0, x1, size), np.linspace(y1, y0, size))
        slope_x, slope_y = np.gradient(grade(x, y))
        slope = np.hypot(slope_x, slope_y) * (size / (x1 - x0))
        rng = np.random.default_rng(40)
        broad = tile_noise(size, 27, 25, rng)
        grain = tile_noise(size, 103, 99, rng)
        trees = np.clip((broad + .23 * np.sin((x - y) * .03) + .40 * grain + slope * .54 - .27) * 1.9, 0, 1)
        tan = np.array((.492, .414, .238))
        olive = np.array((.239, .296, .136))
        swatch = tan[None, None, :] * (1 - trees[:, :, None]) + olive[None, None, :] * trees[:, :, None]
        variation = (broad * .050 + grain * .036 + tile_noise(size, 564, 566, rng) * .049 + rng.normal(0, .024, (size, size)))[:, :, None]
        png(path, np.rint(np.clip(swatch + variation, 0, 1) * 255).astype(np.uint8))
    image = bpy.data.images.load(str(path), check_existing=True)
    image["antId"] = "alder.district.foothills.albedo"
    image.pack()
    tree = material.node_tree
    albedo = tree.nodes.new("ShaderNodeTexImage")
    albedo.image = image
    tree.links.new(albedo.outputs["Color"], tree.nodes.get("Principled BSDF").inputs["Base Color"])
    return material


def pine(part, x, y, z, height, rng, boughs, bark, tiers=7):
    """A broken silhouette and overlapping whorls from mottled lower limbs up to the leader."""
    width = height * rng.uniform(.138, .235)
    lean = rng.uniform(-.055, .055) * height
    part.turned((x, y, z - .28), [(height * .022, 0), (height * .006, height * .89)], bark, 6)
    for tier in range(tiers):
        t = tier / tiers
        phase = rng.random() * math.tau
        center = z + height * (.18 + t * .80)
        extent = width * (.93 - .80 * t) * rng.uniform(.81, 1.25)
        span = 7 if tiers < 7 else 10
        rim = []
        for j in range(span):
            angle = phase + j * math.tau / span
            reach = extent * rng.uniform(.70, 1.18)
            rim.append((x + lean*t + math.cos(angle)*reach, y + math.sin(angle)*reach,
                        center + height * rng.uniform(-.059, .061)))
        apex = (x + lean*(t + .14), y, min(z + height, center + height * (.28 - .068*t)))
        first = len(part.vertices)
        part.vertices.extend(rim + [apex])
        tone = min(len(boughs)-1, int(t*len(boughs)))
        for j in range(span):
            part.face((first+j, first+(j+1)%span, first+span), boughs[tone], True)


def build(export, palette):
    hills = collection(export, "Surrounding Sierra foothills", (0, 0, 0))
    mesh = Part("Layered California foothill terrain meshes", "district.horizon.foothills", 16)
    material = ground_material(palette)
    nx, ny = 137, 132
    x0, x1, y0, y1 = BOUNDS
    xs, ys = np.meshgrid(np.linspace(x0, x1, nx), np.linspace(y0, y1, ny))
    zs = grade(xs, ys)
    mesh.vertices.extend(zip(xs.ravel().tolist(), ys.ravel().tolist(), zs.ravel().tolist()))
    uv = [((p[0] - x0) / (x1 - x0), (p[1] - y0) / (y1 - y0)) for p in mesh.vertices]
    for j in range(ny - 1):
        for i in range(nx - 1):
            p = j * nx + i
            ids = (p, p + 1, p + nx + 1, p + nx)
            mesh.face(ids, material, True, tuple(uv[index] for index in ids))
    mesh.finish(hills)

    rng = random.Random(695342)
    forest_count = 0
    for index, (cx, cy, _, sx, sy) in enumerate(FOOTHILLS):
        woodland = Part("Cedar and pine ridge silhouettes", f"district.horizon.woodland.{index:02}", 1.8)
        boughs = [palette.plain(f"Foothill woodland {name}", color, .91, double=True) for name,color in (
            ("shade", (.021, .045, .026)), ("cool", (.029, .071, .049)),
            ("warm", (.045, .09, .048)), ("distant", (.057, .119, .078)), ("rim", (.106,.165,.092)))]
        bark = palette.plain("Foothill scrub trunks", (.104, .069, .043), .97)
        for _ in range(7):
            ax = cx + rng.uniform(-.99, .99) * sx
            ay = cy + rng.uniform(-1.05, 1.05) * sy
            h = rng.uniform(4.2, 8.4)
            for i in range(rng.randrange(7,16)):
                x = ax + rng.gauss(0, 6.3)
                y = ay + rng.gauss(0, 5.2)
                if not x0+1 < x < x1-1 or not y0+1 < y < y1-1:
                    continue
                z = float(grade(x, y))
                if z < 1.9:
                    continue
                pine(woodland, x,y,z-.13,h*rng.uniform(.58,1.26),rng,boughs,bark,5)
                forest_count += 1
        if woodland.faces:
            woodland.finish(hills)
    return {"collection": hills.name, "boundsXY": BOUNDS, "openTownBoundsXY": TOWN_CLEARANCE,
            "innerGroundZ": -.24, "maxTerrainZ": round(float(zs.max()), 3), "treeSilhouettes": forest_count,
            "collisionAsset": "asset://Game/Terrain/Foothills.antheight"}
