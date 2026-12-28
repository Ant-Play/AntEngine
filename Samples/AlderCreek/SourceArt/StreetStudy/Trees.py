"""Photographic planting and soft, irregular silhouettes for the foothills."""

from pathlib import Path
import bpy, random, numpy as np, sys
from math import cos, sin, tau, pi
from mathutils import Vector
from Surface import Part, packed, png, image_pixels, SOURCES
from Foothills import grade
from Harvest import bed
from RoadProfile import road_z


def plant(d):
    stock, rng = d.stock, d.rng
    for x, y in ((6.9, -2.42), (16.38, -10.48), (-15.48, -2.31), (-7.29, -2.32)):
        stock.place(
            "silver.shop.hydrants",
            "fire_hydrant",
            (x, y, 0.021),
            0.861,
            rng.uniform(-0.3, 0.23),
            axis="height",
            use=range(5) if x > 0 else range(5, 10),
        )
    stock.flush(d.col, "silver.shop.hydrants", "Enamelled hydrants and cast brass caps")
    for j, x in enumerate((-2.54, 1.65, 3.7, 7.562)):
        stock.place(
            "silver.shop.plants",
            "potted_plant_02",
            (x + 0.369, 2.415, 1.069),
            0.41 + 0.036 * (j % 3),
            0.55 * j,
            axis="height",
        )
    stock.flush(d.col, "silver.shop.plants", "Counter succulents", vg=False)
    # Tuck the root balls inside existing grates and beds. The walking routes stay clear.
    trees = [(-13.8, -1.62), (-8.93, -2.28), (10.78, -2.03), (20.45, -11.18), (-11.46, -11.08)]
    for i, (x, y) in enumerate(trees):
        for s in (-1, 1):
            stock.place(
                "silver.trees.grates", "shrub_02", (x + 0.232 * s, y + 0.129, 0.028), 0.436, 2.91 * i + s, i + s
            )
            stock.place(
                "silver.trees.grates", "flower_gazania", (x + 0.211 * s, y - 0.18, 0.044), 0.418, i * 0.837, i + s
            )
    stock.flush(d.col, "silver.trees.grates", "Leaf litter, groundcover and gazanias", vg=False)
    p = Part("Seeds and dry fallen leaves | toe of the curb", "silver.trees.seeds", 0.42)
    colors = [
        d.pal.plain("Study dry leaf " + str(i), c, 0.88, double=True)
        for i, c in enumerate(
            ((0.122, 0.062, 0.021), (0.346, 0.179, 0.037), (0.247, 0.181, 0.061), (0.112, 0.124, 0.034))
        )
    ]
    for x, y in trees:
        cy = -3.094 if y > -5 else -9.807
        for k in range(164):
            a = x + rng.gauss(0, 1.176)
            b = cy + min(0.762, rng.expovariate(8.9)) * (-1 if cy > -5 else 1)
            if min(abs(a - 8.5), abs(a + 5.6)) < 1.59:
                continue
            z = road_z(b) + 0.005
            t = rng.uniform(0, tau)
            r = rng.uniform(0.019, 0.059)

            def at(u, v, h):
                return a + r * (u * cos(t) - v * sin(t)), b + r * (v * cos(t) + u * sin(t)), z + r * h

            leaf = rng.choice(colors)
            for side in (-1, 1):
                p.panel(
                    [at(-0.89, 0, 0.052), at(0, 0.474 * side, 0.128), at(0.98, 0, 0.036), at(0, 0, 0.015)], leaf
                )
    p.finish(d.col)
    for i, (x, y, w, h) in enumerate(
        [
            (-4.75, 14.32, 4.17, 1.43),
            (10.29, 14.57, 3.25, 0.9),
            (-12.25, 13.79, 1.82, 1.23),
            (-3.54, 7.93, 2.0, 0.46),
            (12.74, 8.91, 1.21, 0.85),
            (22.05, 9.038, 3.62, 0.43),
        ]
    ):
        for k in range(6):
            u = x + rng.uniform(-w / 2, w / 2)
            v = y + rng.uniform(-h / 2, h / 2)
            stock.place(
                "silver.trees.lane",
                "shrub_02",
                (u, v, float(grade(u, v)) - 0.083),
                rng.uniform(0.592, 1.28),
                k * 0.644,
                k,
            )
    stock.flush(d.col, "silver.trees.lane", "Orchard fence | shrub understorey", vg=False)
    for i, (x, y) in enumerate(
        [
            (-5.49, 11.332),
            (-11.407, 9.27),
            (3.284, 18.208),
            (-1.732, 26.83),
            (4.318, 24.746),
            (-10.133, 15.875),
            (13.449, 21.423),
        ]
    ):
        for k in range(5):
            xx = x + (k - 2) * 0.64
            yy = y + rng.uniform(-0.43, 0.435)
            stock.place(
                "silver.garden.shrubs",
                "shrub_02",
                (xx, yy, bed(xx, yy) - 0.127),
                rng.uniform(0.721, 1.356),
                k * 1.715,
                k + i,
            )
    stock.flush(d.col, "silver.garden.shrubs", "Cedar Heights | bankside shrubs", vg=False)
    needles(d)


def needles(d):
    # Each crown is made from cropped, crossed photographic shoots, around
    # actual limbs and an exposed trunk. No camera-facing billboards.
    maps = d.maps

    def load(key):
        return image_pixels(maps.raw / SOURCES["pine_tree_01"]["files"]["twig_" + key]["file"])

    paths = [maps.root / ("needle-" + name + ".png") for name in ("color", "normals", "response")]
    c = load("diff")
    a = load("alpha")[:, :, 0]
    cm = np.dstack((c, a))
    for f, b in zip(paths, [cm, load("nor_gl"), load("arm")]):
        png(f, packed(b))
    foliage = d.pal.plain("Study incense cedar", (1, 1, 1), 0.774, 0, double=True)
    maps.apply(foliage, None, (0.846, 0.811, 0.725), False, paths, True)
    foliage["antDiffuseWrap"] = 0.355
    bark = maps.apply(d.pal.plain("Study snag bark", (1, 1, 1), 0.882), "bark", (0.638, 0.574, 0.478))
    rng = random.Random(551)
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
    from TownLayout import CEDAR_ROWS

    for g, rows in enumerate(CEDAR_ROWS):
        p = Part("Windbreak | foothill cedars " + str(g), "silver.trees.pine." + str(g), 1.14)
        for x, y, h in rows:
            z = float(grade(x, y)) - 0.09
            bend = Vector((0.253, 0.051, h))
            foot = Vector((x, y, z))
            path = [foot + bend * t for t in (0, 0.16, 0.33, 0.49, 0.65, 0.83, 0.987)]
            from DistrictGeometry import bark_limb

            bark_limb(p, path, [h * k for k in (0.019, 0.016, 0.012, 0.01, 0.006, 0.003, 0.001)], bark, 10)
            for ring in range(18):
                f = ring / 18
                az = ring * 2.399
                for k in range(rng.randrange(5, 9)):
                    angle = az + tau * k / 7 + rng.uniform(-0.274, 0.276)
                    side = Vector((-sin(angle), cos(angle), 0))
                    out = Vector((cos(angle), sin(angle), rng.uniform(-0.19, 0.28) + f**3 * 0.9)).normalized()
                    start = foot + bend * (0.187 + 0.8 * f + rng.uniform(-0.035, 0.017))
                    length = h * rng.uniform(0.102, 0.183) * (1.057 - f * 0.83)
                    limb = [
                        start,
                        start + out * length * 0.54 - Vector((0, 0, length * 0.094)),
                        start + out * length,
                    ]
                    bark_limb(p, limb, [0.013 * length, 0.007 * length, 0.002 * length], bark, 4)
                    for j in range(7):
                        t = (j + 0.5) / 8
                        pos = limb[0].lerp(limb[2], t) - Vector((0, 0, sin(t * pi) * length * 0.092))
                        shoot = out * 0.72 + side * (0.91 if j % 2 else -0.91) + Vector((0, 0, 0.225))
                        shoot.normalize()
                        for up in (side, Vector((0, 0, 1))):
                            along = shoot * length * rng.uniform(0.312, 0.507)
                            width = along.cross(up).normalized() * length * 0.142
                            p.panel(
                                [pos - width, pos + width, pos + along + width, pos + along - width],
                                foliage,
                                [(0.029, 0.553), (0.218, 0.553), (0.218, 0.988), (0.029, 0.988)],
                            )
        p.finish(d.col)


def ridge(items):
    """Rebuild only the canopy, leaving the exact terrain and original root anchors intact."""
    bark = bpy.data.materials["Foothill scrub trunks"]
    leaves = [
        bpy.data.materials["Foothill woodland " + tone] for tone in ("shade", "cool", "warm", "distant", "rim")
    ]
    for m in leaves:
        m["antDiffuseWrap"] = 0.29
    for key, base in sorted(items.items()):
        if not key.startswith("district.horizon.woodland."):
            continue
        old = base.data.vertices
        # Foothills.pine uses two six-sided trunk rings and five eight-point crowns.
        if len(old) % 52:
            raise ValueError("Unexpected source topology " + key)
        rng = random.Random("Sierra/" + key)
        p = Part(base.name, key, 1.8)
        for j in range(0, len(old), 52):
            foot = sum((old[j + i].co for i in range(6)), Vector()) / 6
            h = (old[j + 6].co.z - foot.z) / 0.89
            if not 1.8 < h < 11:
                raise ValueError((key, h))
            tree = Vector((rng.uniform(-0.043, 0.039) * h, rng.uniform(-0.032, 0.034) * h, h + 0.28))
            p.tube([foot, foot + tree * 0.86], h * 0.011, bark, 5)
            width = h * rng.uniform(0.122, 0.216)
            rise = rng.uniform(0.118, 0.348)
            tone = rng.randrange(0, 3)
            count = rng.randint(7, 10)
            for tier in range(count):
                t = tier / count
                z = rise + t * (1.0 - rise)
                at = foot + tree * z
                head = at + tree * min(1 - z, 0.174)
                radius = width * (1.0 - t) ** 0.71 * rng.uniform(0.81, 1.12)
                phi = rng.random() * tau
                k0 = len(p.vertices)
                p.vertices.extend([head, at - tree * 0.04])
                # Alternate long, drooping sprays and deeply recessed notches.
                branches = rng.randint(5, 8)
                for q in range(2 * branches):
                    a = phi + (q + rng.uniform(-0.28, 0.28)) * pi / branches
                    r = radius * (rng.uniform(0.22, 0.47) if q % 2 else rng.uniform(0.71, 1.21))
                    sag = r * rng.uniform(-0.43, 0.17) + h * rng.uniform(-0.033, 0.035)
                    p.vertices.append(at + Vector((cos(a) * r, sin(a) * r, sag)))
                for q in range(2 * branches):
                    l = k0 + 2 + q
                    b = k0 + 2 + (q + 1) % (2 * branches)
                    idx = min(4, max(0, tone + int(2 * t) + rng.choice([0, 0, -1, 0, 1])))
                    p.face((l, b, k0), leaves[idx], smooth=True)
                    p.face((b, l, k0 + 1), leaves[max(0, idx - 1)])
        temp = p.finish(base.users_collection[0])
        base.data = temp.data
        bpy.data.objects.remove(temp, do_unlink=True)
