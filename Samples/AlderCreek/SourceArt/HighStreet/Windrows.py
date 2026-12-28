"""Curl dry leaves along the gutter. One original visibility cell per tree."""
from math import sin, cos, pi, tau
from random import Random
import bpy
from RoadProfile import road_z
from PublicRealm import CROSSINGS

SITES = ((-13.8,-3.107), (-8.93,-3.107), (10.78,-3.107), (20.45,-9.799), (-11.46,-9.799))


def clear(x, y):
    # Keep leaves off inlet bars and ramps.
    if min(abs(x - crossing) for crossing in CROSSINGS) < 1.59:
        return False
    if abs(y + 3.19) < .24 and min(abs(x - u) for u in (-16.4, -2.8, 11.3, 23.5)) < .44:
        return False
    if abs(y + 9.687) < .19 and min(abs(x - u) for u in (-16.4, -2.8, 10.6, 23.8)) < .42:
        return False
    return True


def leaf(p, rng, x, y, radius, plant, rib):
    angle = rng.uniform(0, tau)
    c, s = cos(angle), sin(angle)
    width = rng.uniform(.42, .67)
    curve = rng.uniform(-.16, .16)
    fold = rng.uniform(.08, .29)
    pitch = rng.uniform(.09, .25)
    twist = rng.uniform(-.056, .056)
    # A shallow fold and a stiffer raised tip. Keep the lowest point on
    # the road for all windrows, including the far side of the camber.
    def at(u, v, raised=0.):
        a, b = (2 * u - 1) * radius, (v + curve * sin(pi * u)) * radius
        xx, yy = x + a * c - b * s, y + b * c + a * s
        height = fold * abs(v) + twist * v * (2 * u - 1) + pitch * (u - .35) ** 2
        return xx, yy, road_z(yy) + .0017 + radius * (height + raised)
    def half(u):
        return .014 + width * max(0., sin(pi * u ** .85)) ** .79
    n = 16
    for sign in (-1, 1):
        rows = []
        for i in range(n + 1):
            u = i / n
            b = sign * half(u)
            tooth = rng.uniform(.86, .925) if i % 2 else rng.uniform(.966, 1.)
            rows.append([at(u, 0), at(u, .62 * b, .012 * sin(pi * u)), at(u, tooth * b)])
        for prev, new in zip(rows, rows[1:]):
            for j in range(2):
                p.panel([prev[j], new[j], new[j+1], prev[j+1]][::sign], plant)
        if radius > .035:
            for k in range(1, 5):
                u = .138 * k
                v = u + .136
                p.panel([at(u, 0, .017), at(u+.017, 0, .017),
                         at(v+.008, sign*half(v)*.78, .016), at(v, sign*half(v)*.78, .016)][::sign], rib)
    spine = (-.16, -.06, 0., .13, .29, .46, .63, .80, .97)
    for a, b in zip(spine, spine[1:]):
        x0, x1 = .019 * (1.14 - a), .019 * (1.14 - b)
        p.panel([at(a,-x0,.014), at(b,-x1,.014), at(b,x1,.014), at(a,x0,.014)], rib)


def windrows(kit):
    colors = [bpy.data.materials["Study dry leaf " + str(i)] for i in range(4)]
    rib = bpy.data.materials["Promenade midrib"]
    result = {}
    placed = []
    for i, (x, y) in enumerate(SITES):
        rng = Random(3541 + 12 * i)
        key = "silver.trees.seeds" + ("" if i == 0 else ".zone." + str(i))
        p = kit.panel("Gutter leaf drift", .24)
        count = 0
        for _ in range(152):
            xx = x + rng.gauss(0, .91)
            yy = y + min(.91, rng.expovariate(6.1)) * (-1 if y > -5 else 1)
            r = rng.uniform(.022, .053)
            if abs(xx - x) > 2.35 or not clear(xx, yy):
                continue
            if any((xx - px)**2 + (yy - py)**2 < (.76 * (r + pr))**2 for px, py, pr in placed):
                continue
            placed.append((xx, yy, r))
            leaf(p, rng, xx, yy, r, rng.choice(colors), rib)
            count += 1
        if count < 32:
            raise ValueError((key, count))
        kit.finish(key, p, replace=True)
        result[key] = count
    return result
