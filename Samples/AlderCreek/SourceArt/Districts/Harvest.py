"""September at Alder Creek. Metric sets in the local frames of the four live regions."""

import argparse
import json
import math
from math import cos, sin, tau
from pathlib import Path
import random
import sys

import bpy
from mathutils import Vector

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent)]
from DistrictGeometry import collection, ellipsoid
from TownGeometry import Part, lettering, camera
from TownMaterials import Palette
from StreetSurfaces import material
from Hillside import HOMES, landscape_height


def offset(p, a, r, dz=0):
    return (p[0] + r * cos(a), p[1] + r * sin(a), p[2] + dz)


def bed(x, y):
    # Match the two authored triangles of the heightfield, including the sloped perimeter.
    i, j = (x + 17) * 66 / 39, (y + 7) * 88 / 55
    k, l = math.floor(i), math.floor(j)
    s, t = i - k, j - l

    def height(dx, dy):
        return landscape_height(-17 + (k + dx) * 39 / 66, -7 + (l + dy) * 55 / 88)

    return (1 - max(s, t)) * height(0, 0) + min(s, t) * height(1, 1) + abs(s - t) * height(int(s > t), int(t > s))


class Harvest:
    def __init__(self, root, p):
        self.root = root
        self.r = random.Random(97505)

        def paint(name, *args, **kw):
            return p.plain("Creek " + name, *args, **kw)

        self.iron = paint("forged fittings", (0.040, 0.059, 0.067), 0.37, 0.68)
        self.brass = paint("antique gold", (0.631, 0.39, 0.107), 0.32, 0.75)
        self.cream = paint("ivory lettering", (0.95, 0.79, 0.452), 0.468, 0.07)
        self.red = paint("cranberry red", (0.512, 0.021, 0.016), 0.346, 0.128)
        self.jade = paint("spruce paint", (0.015, 0.123, 0.098), 0.376, 0.153)
        self.light = paint("honey glass", (0.91, 0.756, 0.387), 0.313, 0.033, (1.48, 0.835, 0.316))
        self.tile = paint("glazed earthenware", (0.380, 0.104, 0.048), 0.561)
        self.stone = paint("fieldstone", (0.262, 0.226, 0.153), 0.86)
        self.core = paint("saffron", (0.512, 0.191, 0.024), 0.654, double=True)
        self.green = [
            paint("leaf " + str(i), c, 0.777, double=True)
            for i, c in enumerate(
                ((0.046, 0.114, 0.024), (0.119, 0.222, 0.034), (0.238, 0.329, 0.064), (0.345, 0.291, 0.094))
            )
        ]
        self.flowers = [
            paint("poppy " + str(i), c, 0.638, double=True)
            for i, c in enumerate(
                ((0.777, 0.046, 0.012), (0.994, 0.539, 0.021), (0.986, 0.822, 0.527), (0.376, 0.078, 0.187))
            )
        ]
        self.wood = material(p, "Creek oak boards", "timber", 1.01, 761, (0.708, 0.478, 0.288), size=1024)
        self.board = material(p, "Creek mill siding", "timber", 1.01, 761, (0.672, 0.144, 0.067), size=1024)
        self.paper = paint("newsprint", (0.858, 0.784, 0.573), 0.795)
        self.glass = paint("midnight panes", (0.038, 0.082, 0.101), 0.189, 0.45)
        self.silver = paint("polished steel", (0.74, 0.76, 0.791), 0.24, 0.884)
        self.ink = paint("blue ink", (0.016, 0.027, 0.058), 0.49)
        self.butter = paint("butter", (0.929, 0.617, 0.234), 0.677)

    def group(self, key, name):
        self.region = collection(self.root, name)
        self.prefix = "harvest." + key + "."

    def part(self, name, tag, period=1.01):
        return Part(name, self.prefix + tag, period)

    def label(self, tag, text, center, h, w, color, back=False, script=False, depth=0.005):
        obj = lettering(
            self.region,
            text,
            self.prefix + tag,
            text,
            center,
            h,
            w,
            color,
            font="Lobster-Regular" if script else "BebasNeue-Regular",
            depth=depth,
        )
        if back:
            obj.rotation_euler.z = math.pi
        obj.data.resolution_u = 7
        obj.data.bevel_resolution = 1

    def finish(self, p, bevel=0):
        obj = p.finish(self.region, bevel)
        if bevel:
            obj.modifiers["Edge catchlights"].segments = 2

    def leaf(self, p, start, a, r, w, dz, m):
        mid = offset(start, a, r * 0.57, dz * 0.56 + r * 0.25)
        tip = offset(start, a, r, dz)
        edge1 = offset(mid, a + tau / 4, w, -0.011)
        edge2 = offset(mid, a - tau / 4, w, -0.011)
        p.panel([start, edge2, mid], m)
        p.panel([mid, edge2, tip], m)
        p.panel([tip, edge1, mid], m)
        p.panel([mid, edge1, start], m)

    def bloom(self, p, c, a, r, color):
        # Raised, five-lobed corolla pointing outwards and up.
        center = Vector(c)
        u = Vector((-sin(a), cos(a), 0)) * r
        v = Vector((-cos(a) * 0.66, -sin(a) * 0.66, 0.751)) * r
        n = Vector((0.751 * cos(a), 0.751 * sin(a), 0.66)) * r

        def vertex(t, d, b):
            return tuple(center + u * (d * cos(t)) + v * (d * sin(t)) + n * b)

        for k in range(5):
            t = k * tau / 5
            p.panel(
                [
                    c,
                    vertex(t - 0.68, 0.52, 0.04),
                    vertex(t - 0.32, 1, 0.37),
                    vertex(t + 0.32, 1, 0.37),
                    vertex(t + 0.68, 0.52, 0.04),
                ],
                color,
            )
        p.panel([vertex(i * tau / 7, 0.31, 0.18) for i in range(7)], self.core)

    def posy(self, p, c, r, tone, flowers=9):
        for i in range(34):
            a = i * 2.4
            d = self.r.uniform(0.28, 1)
            self.leaf(
                p,
                offset(c, a, r * d * 0.44, -r * 0.08),
                a,
                r * d,
                0.132 * r,
                r * (0.84 - 1.21 * d + self.r.uniform(-0.35, 0.31)),
                self.green[self.r.randrange(3)],
            )
        for i in range(flowers):
            a = i * 2.4
            d = self.r.uniform(0.11, 1.07)
            tip = offset(c, a, r * d, r * (0.83 - 0.37 * d + self.r.uniform(-0.06, 0.14)))
            p.tube([c, tip], 0.009 * r, self.green[1], 4)
            self.bloom(p, tip, a, self.r.uniform(0.139, 0.23) * r, self.flowers[(tone + (i % 5 == 0)) % 4])

    def basket(self, p, c, tone):
        x, y, z = c
        p.turned(
            c, [(0.115, -0.225), (0.181, -0.178), (0.251, -0.082), (0.268, -0.013), (0.261, 0.012)], self.tile, 24
        )
        p.turned(c, [(0.268, -0.052), (0.274, -0.021), (0.268, -0.008)], self.brass, 24)
        for a in (0, tau / 3, 2 * tau / 3):
            p.tube([offset(c, a, 0.241, -0.026), (x, y, z + 0.489)], 0.005, self.iron, 5)
        self.posy(p, c, 0.298, tone, 17)
        for i in range(10):
            a = i * 2.4
            tip = offset(c, a, 0.29)
            for j in range(self.r.randrange(3, 9)):
                tip = offset(tip, a, 0.012, -0.047)
                self.leaf(p, tip, a + (-0.69 if j % 2 else 0.69), 0.069, 0.043, -0.06, self.green[j % 3])
            if i % 2:
                self.bloom(p, tip, a, 0.038, self.flowers[tone])

    def flowerbank(self, p, x0, y0, x1, y1, zbase):
        for i in range(math.ceil(math.hypot(x1 - x0, y1 - y0) / 0.53)):
            t = i * 0.53 / math.hypot(x1 - x0, y1 - y0)
            x = x0 + (x1 - x0) * t + self.r.uniform(-0.075, 0.075)
            y = y0 + (y1 - y0) * t + self.r.uniform(-0.075, 0.075)
            z = zbase(x, y)
            self.posy(p, (x, y, z + 0.144), self.r.uniform(0.243, 0.373), self.r.choice((0, 1, 2, 3)), 6)
            ellipsoid(p, (x, y, z + 0.122), (0.326, 0.279, 0.182), self.green[0], 4, 7, 921 + i)
            for direction in (-1, 1):
                a = math.atan2(y1 - y0, x1 - x0) + direction * math.pi / 2
                sx, sy, _ = offset((x, y, z), a, 0.28)
                ellipsoid(p, (sx, sy, zbase(sx, sy) + 0.046), (0.145, 0.133, 0.102), self.stone, 3, 6, 811 + i)

    def lawn(self, p, patches, height):
        # Geometric tufts, seed heads and wildflowers. Pick roots on the same triangle as the player.
        for xc, yc, rx, ry, count in patches:
            for _ in range(count):
                a = self.r.random() * tau
                f = self.r.random() ** 0.5
                x, y = xc + rx * cos(a) * f, yc + ry * sin(a) * f
                z = height(x, y)
                if z < -1:
                    continue
                scale = self.r.uniform(0.056, 0.216) * (1.19 - 0.45 * f)
                m = self.r.randrange(3)
                for k in range(self.r.randint(5, 11)):
                    b = k * 2.4 + a
                    base = offset((x, y, z - 0.014), b, scale * self.r.uniform(0, 0.49))
                    h = scale * self.r.uniform(0.48, 1.28)
                    end = offset(base, b, h * self.r.uniform(0.21, 0.84), h)
                    width = self.r.uniform(0.005, 0.019)
                    p.panel(
                        [offset(base, b - tau / 4, width), offset(base, b + tau / 4, width), end],
                        self.green[m + (k % 3 == 1)],
                    )
                if self.r.random() < 0.095:
                    end = offset((x, y, z), a, 0.049, scale * 1.74)
                    p.tube([(x, y, z - 0.01), end], 0.003, self.green[1], 3)
                    self.bloom(p, end, a, 0.033, self.flowers[self.r.choice((0, 1, 1, 2))])

    def garden(self):
        self.group("garden", "Cedar Heights | porch gardens and wild meadows")
        p = self.part("Sconces, louvers and cypress window boxes", "porches")
        pots = self.part("Deep window boxes with trailing nasturtium", "sills")
        for i, house in enumerate(HOMES):
            x, y, z = house.at
            sides = ((-1.97, 0.81), (1.89, 0.81))
            if i == 1:
                sides = ((-1.69, 0.91), (1.767, 0.87))
            if i == 2:
                sides = ((-1.75, 0.83), (1.92, 0.58))
            for j, (dx, dz) in enumerate(sides):
                vx = x + dx
                for v in (-1, 1):
                    p.box((vx + v * 0.434, y - 0.127, z + dz - 0.147), (0.041, 0.261, 0.264), self.iron)
                    p.tube(
                        [(vx + v * 0.434, y - 0.244, z + dz - 0.12), (vx + v * 0.434, y - 0.092, z + dz - 0.31)],
                        0.019,
                        self.iron,
                        6,
                    )
                p.box((vx, y - 0.178, z + dz - 0.133), (1.076, 0.227, 0.204), self.jade)
                for shift in (-0.062, -0.209):
                    p.box((vx, y - 0.287, z + dz + shift), (1.105, 0.035, 0.041), self.cream)
                for k in range(4):
                    self.posy(
                        pots, (vx - 0.39 + 0.26 * k, y - 0.19, z + dz - 0.027), 0.144, (i + j + k // 3) % 4, 6
                    )
            for v in (-1, 1):
                # Warm pools of color within the shaded porch.
                u = x + v * 0.849
                p.box((u, y - 0.057, z + 1.73), (0.114, 0.094, 0.279), self.iron)
                p.turned((u, y - 0.168, z + 1.622), [(0.073, 0), (0.103, 0.215)], self.light, 6)
                p.turned((u, y - 0.168, z + 1.587), [(0.038, 0), (0.083, 0.018), (0.083, 0.045)], self.iron, 12)
                p.turned(
                    (u, y - 0.168, z + 1.83),
                    [(0.131, 0), (0.136, 0.022), (0.031, 0.092), (0.022, 0.126)],
                    self.iron,
                    12,
                )
                for k in range(6):
                    a = k * tau / 6
                    p.tube(
                        [
                            offset((u, y - 0.168, z + 1.622), a, 0.072),
                            offset((u, y - 0.168, z + 1.836), a, 0.103),
                        ],
                        0.007,
                        self.iron,
                        5,
                    )
            if i != 3:
                zc = z + house.wall + house.rise * 0.234
                p.box((x, y - 0.029, zc), (0.614, 0.126, 0.394), self.cream)
                for k in range(6):
                    p.box((x, y - 0.096, zc + 0.127 - k * 0.051), (0.531, 0.067, 0.031), self.jade)
            w = house.width * 0.5
            for side in (-1, 1):
                # Vent trim beneath the eaves and downspout collars on both flanks.
                for y1 in (y + 0.24, y + house.length - 0.24):
                    for z1 in (0.6, 1.85):
                        p.box((x + side * (w + 0.052), y1, z + z1), (0.065, 0.13, 0.052), self.iron)
                for j in range(14):
                    p.box(
                        (x + side * (w + 0.122), y + (j + 0.4) * house.length / 14, z + house.wall - 0.184),
                        (0.218, 0.082, 0.084),
                        self.cream,
                    )
        self.finish(p, 0.004)
        self.finish(pots)
        bloom = self.part("Shasta daisies and blanketflower edging", "borders")
        for house in HOMES[:3]:
            x, y, z = house.at
            for side in (-1, 1):
                # Keep stair width, turning spaces and the lower ramp free.
                dx = x + side * (house.width * 0.5 + 0.345)
                if -1.88 < dx < 1.88:
                    continue
                self.flowerbank(bloom, dx, y + 0.21, dx, y + house.length - 0.26, bed)
        for a, b, c, d in [
            (-8.51, 24.86, -2.38, 24.03),
            (5.21, 26.44, 5.29, 31.13),
            (-14.16, 11.12, -9.29, 12.68),
            (-7.12, 6.22, -6.18, 6.22),
            (1.06, 18.4, 4.14, 20.27),
        ]:
            self.flowerbank(bloom, a, b, c, d, bed)
        self.finish(bloom)
        for i, beds in enumerate(
            (
                [
                    (-11.8, 6.67, 2.27, 5.41, 1260),
                    (-6.8, 10.71, 4.17, 1.36, 771),
                    (-13.28, 18.76, 2.71, 5.32, 1060),
                    (-4.67, 13.81, 2.8, 1.51, 471),
                    (-2.08, 4.23, 0.21, 3.14, 488),
                ],
                [
                    (2.58, 16.42, 4.39, 4.56, 1812),
                    (3.86, 22.41, 3.16, 4.51, 1796),
                    (-1.44, 26.89, 5.96, 2.61, 1429),
                    (12.94, 17.66, 1.84, 8.22, 1877),
                    (11.58, 25.12, 0.41, 3.05, 421),
                ],
                [
                    (1.76, 32.32, 3.64, 6.9, 1587),
                    (-6.84, 28.29, 4.46, 4.19, 1515),
                    (-6.58, 21.12, 2.9, 3.14, 648),
                    (13.16, 33, 2.8, 6.3, 1152),
                    (5.03, 39.73, 7.9, 2.65, 1481),
                ],
            )
        ):
            p = self.part("Foxtail, fescue and wild poppy " + str(i + 1), f"slope.{i}")
            self.lawn(p, beds, bed)
            self.finish(p)

        # New details are outside the rail, including the deck return at the guest book.
        p = self.part("Oak handrails and painted rail planters", "rails")
        for ix, (x, y, z) in enumerate(
            [
                (-1.755, 2.97, 0.476),
                (1.755, 6.24, 0.934),
                (3.28, 11.38, 1.45),
                (6.24, 11.38, 1.919),
                (11.175, 14.71, 2.69),
                (7.625, 17.58, 3.13),
                (7.625, 24.66, 3.71),
                (11.175, 27.91, 4.25),
            ]
        ):
            horizontal = 2 <= ix <= 3

            def panel(u, v, h, dx, dy, dz, m):
                p.box(
                    (x + (u if horizontal else v), y + (v if horizontal else u), z + h),
                    (dx if horizontal else dy, dy if horizontal else dx, dz),
                    m,
                )

            panel(0, 0, 0.838, 1.04, 0.245, 0.184, self.jade)
            for h in (0.786, 0.906):
                panel(0, 0, h, 1.065, 0.261, 0.032, self.wood)
            for t in (-0.35, 0.35):
                panel(t, 0, 0.784, 0.041, 0.512, 0.058, self.iron)
            for k in range(4):
                offset1 = 0.27 * (k - 1.5)
                self.posy(
                    p,
                    (x + (offset1 if horizontal else 0), y + (0 if horizontal else offset1), z + 0.936),
                    0.144,
                    (ix + k // 2) % 4,
                    5,
                )
        self.finish(p)

    def studio_prints(self):
        p = self.part("Letterpress window | a six print valley series", "printshop")
        for i, px in enumerate((-13.7, -13.1, -12.5, -9.5, -8.9, -8.3)):
            # Each plane sits in the original mat and frame.
            p.box((px, 1.094, 1.696), (0.445, 0.008, 0.639), self.paper)
            p.box((px, 1.086, 1.727), (0.392, 0.009, 0.475), (self.ink, self.jade, self.red)[i % 3])
            skyx = px + 0.047 * cos(i * 2.04)
            sun = [
                (skyx + 0.072 * cos(j * tau / 40), 1.077, 1.851 + 0.072 * sin(j * tau / 40)) for j in range(40)
            ]
            p.panel(sun, self.cream if i % 2 else self.butter)
            for j in range(3):
                points = [(px - 0.196, 1.071 - j * 0.004, 1.491), (px + 0.196, 1.071 - j * 0.004, 1.491)]
                for k in range(12, -1, -1):
                    u = k / 12
                    h = 1.799 - 0.096 * j + 0.032 * sin(i + 8 * u + j * 0.7) + self.r.uniform(-0.017, 0.017)
                    points.append((px + 0.392 * (u - 0.5), 1.071 - j * 0.004, h))
                p.panel(points, [self.butter if i % 2 else self.red, self.jade, self.ink][j])
            for j in range(6):
                at = px + 0.145 * cos(j + 1.6 * i)
                h = self.r.uniform(0.042, 0.117)
                p.panel(
                    [(at - 0.018, 1.052, 1.505), (at + 0.018, 1.052, 1.505), (at, 1.052, 1.522 + h)], self.ink
                )
            self.label(
                "print." + str(i),
                ("EAST RIDGE", "VALLEY", "SUNRISE", "ORCHARD", "WESTWARD", "SUMMIT")[i],
                (px, 1.083, 1.435),
                0.056,
                0.344,
                self.ink,
                depth=0.001,
            )
        self.finish(p)

    def depot(self):
        for i, (x, y, width, h, title) in enumerate(
            [
                (-20.27, 12.58, 8.20, 4.55, "CEDAR  FOUNDRY"),
                (-9.59, 17.88, 8.33, 5.09, "PACIFIC  FREIGHT"),
                (6.81, 16.54, 8.2, 4.48, "ALDER  PRODUCE"),
                (-31.63, -0.55, 8.58, 5.32, "VALLEY  CO-OP"),
                (45.55, -2.82, 10.08, 6.92, "FOOTHILL  MILLS"),
                (26.97, -21.74, 6.62, 4.17, "FARM  SUPPLY"),
            ]
        ):
            p = self.part("Workshop | " + title, f"depot.{i}")
            for side in (-1, 1):
                wood = self.board if i % 3 else self.wood
                for k in range(10):
                    p.box(
                        (x + side * (k + 0.5) * 0.158, y - 0.133, 1.455),
                        (0.151, 0.038, 3.52),
                        wood if k % 4 else self.wood,
                    )
                for z in (0.045, 1.485, 3.041):
                    p.box((x + side * 0.794, y - 0.176, z), (1.585, 0.081, 0.104), self.cream)
                    for k in (0.164, 1.36):
                        p.tube([(x + side * k, y - 0.21, z), (x + side * k, y - 0.23, z)], 0.019, self.iron, 8)
                p.box((x + side * 0.052, y - 0.166, 1.471), (0.081, 0.074, 3.45), self.cream)
                p.tube(
                    [(x + side * 1.48, y - 0.191, 0.117), (x + side * 0.114, y - 0.191, 2.988)],
                    0.049,
                    self.cream,
                    6,
                )
                p.tube(
                    [
                        (x + side * 0.137, y - 0.226, 1.17),
                        (x + side * 0.137, y - 0.324, 1.18),
                        (x + side * 0.137, y - 0.324, 1.416),
                        (x + side * 0.137, y - 0.226, 1.42),
                    ],
                    0.017,
                    self.iron,
                    8,
                )
                xx = x + side * (width * 0.5 + 1.91) * 0.5
                p.box((xx, y - 0.021, 2.059), (1.328, 0.087, 1.686), self.cream)
                for k in range(4):
                    for j in range(5):
                        p.box(
                            (xx + (k - 1.5) * 0.306, y - 0.086, 1.412 + j * 0.322),
                            (0.281, 0.063, 0.297),
                            self.glass if (k + 3 * j + 2 * i) % 11 else self.ink,
                        )
                p.box((xx, y - 0.11, 1.17), (1.536, 0.266, 0.135), wood)
                for u in (width * 0.5 - 0.106, width * 0.5 - 0.259, 1.892):
                    p.box((x + side * u, y - 0.053, h * 0.5 - 0.166), (0.09, 0.08, h + 0.16), wood)
                for j in range(7):
                    p.box((xx, y - 0.036, 0.052 + j * 0.158), (1.604, 0.051, 0.144), wood)
                for j in range(2):
                    p.tube(
                        [
                            (x + side * (1.819 + 0.152 * j), y - 0.229, 3.372),
                            (x + side * (1.819 + 0.152 * j), y - 0.58, 3.92),
                        ],
                        0.033,
                        self.iron,
                        6,
                    )
            p.box((x, y - 0.199, 3.4), (5.462, 0.061, 0.078), self.iron)
            p.box((x, y - 0.314, 3.93), (4.84, 0.714, 0.139), self.jade)
            p.box((x, y - 0.665, 3.92), (4.86, 0.062, 0.036), self.cream)
            z = h + 0.069
            p.box((x, y - 0.068, z), (4.582, 0.152, 0.69), self.jade)
            for off in (-0.311, 0.311):
                p.box((x, y - 0.159, z + off), (4.531, 0.042, 0.036), self.cream)
            for xx in (x - 1.63, x + 1.63):
                p.tube(
                    [
                        (xx, y - 0.166, z + 0.26),
                        (xx, y - 0.537, z + 0.448),
                        (xx, y - 0.703, z + 0.393),
                        (xx, y - 0.721, z + 0.237),
                    ],
                    0.023,
                    self.iron,
                    8,
                )
                p.turned((xx, y - 0.722, z + 0.179), [(0.149, 0), (0.168, 0.022), (0.044, 0.118)], self.iron, 14)
                p.turned((xx, y - 0.722, z + 0.111), [(0.033, 0), (0.057, 0.029), (0.053, 0.079)], self.light, 12)
                p.turned((xx, y - 0.318, 3.463), [(0.146, 0), (0.138, 0.017), (0.132, 0.059)], self.light, 16)
            self.label(f"workshop.{i}", title, (x, y - 0.175, z), 0.361, 3.93, self.cream)
            for k in range(7):
                p.box((x, y - 0.094, z + 0.663 + k * 0.103), (1.14 - 0.075 * k, 0.115, 0.058), self.iron)
            self.finish(p, 0.006)
        p = self.part("Fireweed beneath power lines", "lane.weeds")
        for j in range(2):
            self.lawn(
                p,
                [
                    (x, yy, 0.87 + dx, dy, 240)
                    for x, yy, dx, dy in (
                        (-6.1, 14, 1.3, 1.16),
                        (-2.38, 14.1, 0.79, 1.32),
                        (3.59, 14.55, 1.48, 1.34),
                        (10.1, 14.73, 0.61, 1.53),
                        (-12.32, 15.71, 0.89, 1.51),
                        (10.25, 8.919, 0.30, 0.52),
                        (-1.76, 8.61, 0.83, 0.42),
                        (-13.82, 9.24, 0.99, 0.51),
                        (4.85, 9.19, 1.12, 0.57),
                        (17.99, 8.99, 0.14, 0.48),
                    )
                ],
                lambda x, y: -0.24,
            )
        self.flowerbank(p, -4.717, 13.38, 0.866, 13.34, lambda x, y: -0.24)
        self.flowerbank(p, 7.115, 13.48, 10.66, 13.291, lambda x, y: -0.24)
        self.finish(p)
        # Weathered vented delivery crates sit against the existing workshop and market walls.
        p = self.part("Slatted apple crates and labels", "lane.crates")
        for i, (x, y) in enumerate(
            [(4.03, 8.54), (5.73, 8.54), (-12.58, 17.39), (9.88, 16.14), (-0.85, 7.72), (10.12, 8.51)]
        ):
            for col in range(2):
                xx = x + col * 0.69
                for row in range(1 + (i + col) % 2):
                    z = -0.243 + row * 0.411
                    p.box((xx, y, z + 0.036), (0.646, 0.48, 0.071), self.wood)
                    for u in (-1, 1):
                        for v in (-1, 1):
                            p.box((xx + u * 0.287, y + v * 0.198, z + 0.206), (0.053, 0.053, 0.41), self.board)
                        for k in range(4):
                            p.box((xx, y + u * 0.238, z + 0.061 + k * 0.101), (0.657, 0.036, 0.089), self.wood)
                            p.box((xx + u * 0.319, y, z + 0.061 + k * 0.101), (0.035, 0.429, 0.089), self.wood)
                    p.box((xx, y + 0.261, z + 0.215), (0.217, 0.016, 0.167), self.paper)
                    p.box((xx, y + 0.274, z + 0.209), (0.17, 0.019, 0.081), self.red)
                    if i % 2 == 1 or col == 1:
                        for u in range(5):
                            for v in range(4):
                                ellipsoid(
                                    p,
                                    (
                                        xx + (u - 2) * 0.119,
                                        y + (v - 1.5) * 0.108,
                                        z + 0.374 + self.r.uniform(-0.012, 0.021),
                                    ),
                                    (0.061, 0.055, 0.056),
                                    self.red if i % 2 else self.butter,
                                    5,
                                    8,
                                    107 + i + u,
                                )
        self.finish(p)
        for i, (x, y) in enumerate(
            [(4.37, 8.54), (6.071, 8.54), (-12.243, 17.39), (10.218, 16.14), (-0.509, 7.72), (10.46, 8.51)]
        ):
            self.boxes.append(((x, y, 0.16), (1.349, 0.536, 0.79)))
        p = self.part("Loading lights and enamel address shields", "lane.lamps")
        for x in (-15.61, -4.1, 8.17, 21.64):
            y = 9.41
            p.tube(
                [
                    (x, y, 3.39),
                    (x, y + 0.356, 3.777),
                    (x, y + 1.106, 3.881),
                    (x, y + 1.47, 3.72),
                    (x, y + 1.47, 3.54),
                ],
                0.041,
                self.iron,
                8,
            )
            p.turned(
                (x, y + 1.47, 3.345),
                [(0.257, 0), (0.257, 0.034), (0.138, 0.088), (0.081, 0.173), (0.041, 0.266)],
                self.jade,
                18,
            )
            ellipsoid(p, (x, y + 1.47, 3.332), (0.124, 0.124, 0.135), self.light, 7, 12)
            for z in (2.488, 3.29, 3.47):
                p.turned((x, y, z), [(0.159, 0), (0.16, 0.062)], self.iron, 12)
            p.box((x, y + 0.166, 2.328), (0.263, 0.061, 0.53), self.iron)
            for z in (2.161, 2.27, 2.379, 2.488):
                p.box((x, y + 0.202, z), (0.191, 0.019, 0.045), self.cream)
        self.finish(p)

    def street(self):
        self.group("street", "Main Street | harvest weekend")
        self.boxes = []
        self.depot()
        self.studio_prints()
        p = self.part("Cast armatures, hanging baskets and trailing flowers", "flowerpots")
        for i, x in enumerate((-18.4, -7.9, 7.48, 19.9, 29.4)):
            for s in (-1, 1):
                point = (x + s * 0.523, -2.30, 2.426)
                p.tube(
                    [
                        (x, -2.3, 2.581),
                        (x + s * 0.173, -2.30, 2.823),
                        (x + s * 0.392, -2.30, 2.994),
                        (x + s * 0.492, -2.30, 2.987),
                        (x + s * 0.523, -2.30, 2.908),
                    ],
                    0.021,
                    self.iron,
                    9,
                )
                p.tube([(x, -2.3, 2.916), (x + s * 0.51, -2.3, 2.916)], 0.018, self.brass, 7)
                self.basket(p, point, i % 3)
            for z in (2.573, 2.87):
                p.turned((x, -2.3, z), [(0.093, 0), (0.105, 0.031), (0.087, 0.069)], self.brass, 16)
        self.finish(p)
        # Paired pennant lines above the crossing, framed by an old sign bracket at each end.
        p = self.part("Sun-faded canvas, scalloped cord and opal bulbs", "festival")
        for ix, x in enumerate((-8.24, 8.01, 22.57)):
            y0, y1 = -12.465, -0.09

            def wire(t):
                return Vector(
                    (
                        x + 0.052 * math.sin(t * 11),
                        y0 + (y1 - y0) * t,
                        5.754 - 3.96 * t * (1 - t) + (-1.05 if ix == 0 else 0.28) * t,
                    )
                )

            p.tube([wire(k / 50) for k in range(51)], 0.012, self.iron, 7)
            for j, cy in enumerate((y0, y1)):
                p.box((x, cy, wire(j).z), (0.123, 0.221, 0.348), self.iron)
                p.tube(
                    [(x, cy, wire(j).z - 0.157), (x, cy + (0.23 if j == 0 else -0.23), wire(j).z - 0.067)],
                    0.018,
                    self.iron,
                    6,
                )
            for k in range(23):
                t = (k + 0.5) / 23
                a, b = wire(t - 0.0164), wire(t + 0.0164)
                c = wire(t) + Vector((0.049 + 0.046 * sin(k * 3), 0.027, -0.505 + 0.087 * cos(k * 7)))
                center = (a + b + c) / 3 + Vector((0.057, 0, 0))
                m = self.flowers[(k + ix) % 4]
                for f in ([a, center, c], [c, center, b], [a, b, center]):
                    p.panel(f, m)
                pos = wire(t + 0.019)
                p.turned(pos, [(0.028, -0.084), (0.032, -0.037), (0.023, 0.008)], self.iron, 8)
                ellipsoid(p, pos + Vector((0, 0, -0.105)), (0.046, 0.046, 0.057), self.light, 5, 8)
        self.finish(p)

    def cafe(self):
        self.group("cafe", "Redbird | pie and a pot of coffee")
        p = self.part("Breakfast counter, plated pancakes, cutlery and creamer", "settings")
        for i, y in enumerate((1.60, 4.10, 6.60)):
            x = -2.943
            z = 0.852
            # Leave the middle service space open for the animated tray.
            if i != 1:
                # Pancakes, maple glaze, cream and fresh berries.
                p.turned(
                    (x, y, z),
                    [(0.111, 0), (0.129, 0.009), (0.183, 0.041), (0.177, 0.051), (0.115, 0.027)],
                    self.paper,
                    42,
                )
                for k in range(i + 2):
                    p.turned(
                        (x, y, z + 0.027 + 0.021 * k),
                        [(0.092, 0), (0.108, 0.006), (0.11, 0.018), (0.096, 0.022)],
                        self.butter,
                        32,
                    )
                    p.turned((x, y, z + 0.047 + 0.021 * k), [(0.105, 0), (0.107, 0.003)], self.tile, 33)
                h = z + 0.05 + (i + 1) * 0.021
                p.box((x - 0.014, y + 0.01, h + 0.012), (0.046, 0.039, 0.022), self.cream)
                for j in range(4):
                    u, v, w = offset((x, y, h), 0.57 * j + 0.14, 0.063, 0.013)
                    ellipsoid(p, (u, v, w), (0.016, 0.016, 0.017), self.red, 7, 12)
                for side in (-1, 1):
                    yy = y + 0.241 * side
                    p.box((x, yy, z + 0.003), (0.271, 0.077, 0.005), self.paper)
                    for line in range(2):
                        p.box((x - 0.115 + 0.018 * line, yy, z + 0.006), (0.006, 0.076, 0.002), self.red)
                    p.tube([(x - 0.101, yy, z + 0.011), (x + 0.053, yy, z + 0.011)], 0.007, self.silver, 10)
                    if side < 0:
                        ellipsoid(p, (x + 0.079, yy, z + 0.013), (0.04, 0.02, 0.007), self.silver, 5, 13)
                    else:
                        p.box((x + 0.055, yy, z + 0.013), (0.022, 0.03, 0.006), self.silver)
                        for v in range(4):
                            p.tube(
                                [
                                    (x + 0.055, yy + (v - 1.5) * 0.008, z + 0.013),
                                    (x + 0.098, yy + (v - 1.5) * 0.008, z + 0.019),
                                ],
                                0.0021,
                                self.silver,
                                6,
                            )
            # Colored bud vases on the table and fresh-cut zinnias.
            p.turned(
                (-4.259, y - 0.14, z),
                [(0.061, 0), (0.078, 0.035), (0.072, 0.109), (0.041, 0.191), (0.049, 0.206)],
                self.jade,
                26,
            )
            for k in range(7):
                a = 2.39996 * k
                tip = offset((-4.259, y - 0.14, z), a, k * 0.022, 0.478 - 0.014 * k)
                p.tube(
                    [(-4.259, y - 0.14, z + 0.12), (-4.259, y - 0.14, z + 0.213), tip], 0.003, self.green[1], 5
                )
                self.bloom(p, tip, a, 0.06, self.flowers[(k + i) % 3])
                self.leaf(p, (-4.259, y - 0.14, z + 0.21), a, 0.089, 0.021, 0.05, self.green[k % 3])
        self.finish(p)
        p = self.part("Ribbed chrome soda lights, celadon borders and wall prints", "lighting")
        for y in (3.01, 5.97):
            p.tube([(-0.38, y, 2.86), (-0.38, y, 3.54)], 0.019, self.brass, 8)
            p.turned(
                (-0.38, y, 2.709),
                [(0.128, 0), (0.19, 0.021), (0.192, 0.071), (0.143, 0.117), (0.086, 0.164)],
                self.light,
                32,
            )
            for i in range(3):
                p.turned(
                    (-0.38, y, 2.781 + 0.045 * i),
                    [(0.212 - i * 0.042, 0), (0.211 - i * 0.042, 0.023)],
                    self.jade,
                    32,
                )
            p.turned((-0.38, y, 2.859), [(0.091, 0), (0.049, 0.041), (0.047, 0.112)], self.brass, 28)
        for y in (0.273, 7.65):
            for k in range(2):
                p.box((0, y, 3.397 - 0.036 * k), (10.492, 0.166, 0.029), self.jade if k else self.cream)
        for x in (-4.283, 3.784):
            p.box((x, 7.764, 1.99), (1.09, 0.112, 1.225), self.wood)
            p.box((x, 7.697, 1.99), (0.981, 0.042, 1.141), self.cream)
            p.box((x, 7.671, 1.99), (0.88, 0.021, 1.021), self.red if x < 0 else self.jade)
            for k in range(7):
                p.box((x, 7.651, 1.636 + k * 0.039), (0.78 - k * 0.064, 0.011, 0.012), self.butter)
            self.label(
                ("pie" if x < 0 else "coffee"),
                "Cherry" if x < 0 else "Coffee",
                (x, 7.638, 2.247),
                0.274,
                0.754,
                self.paper,
                script=True,
            )
            self.label(
                ("fresh" if x < 0 else "early"),
                "FRESH PIE" if x < 0 else "RISE & SHINE",
                (x, 7.638, 1.996),
                0.119,
                0.644,
                self.paper,
            )
        self.finish(p, 0.004)

    def cinema(self):
        self.group("cinema", "Orpheum | a Saturday matinee")
        p = self.part("The gilt popcorn warmer and hand folded cartons", "popcorn")
        x, y, z = 0.022, 2.32, 1.065
        p.box((x, y, z + 0.096), (1.105, 0.58, 0.192), self.red)
        p.box((x, y, z + 0.178), (1.148, 0.59, 0.055), self.brass)
        for dx in (-0.51, 0.51):
            for dy in (-0.256, 0.256):
                p.turned(
                    (x + dx, y + dy, z + 0.171),
                    [(0.042, 0), (0.025, 0.091), (0.019, 0.599), (0.043, 0.673)],
                    self.brass,
                    12,
                )
        for i in range(3):
            p.box(
                (x, y, z + 0.862 + i * 0.066),
                (1.242 - i * 0.094, 0.677 - i * 0.072, 0.066),
                self.red if i != 1 else self.brass,
            )
        p.turned(
            (x, y, z + 0.447),
            [(0.109, 0), (0.181, 0.039), (0.191, 0.232), (0.238, 0.26), (0.087, 0.337), (0.077, 0.422)],
            self.silver,
            24,
        )
        for k in range(11):
            for sign in (-1, 1):
                ellipsoid(
                    p, (x + (k - 5) * 0.109, y + sign * 0.349, z + 0.875), (0.02, 0.02, 0.02), self.light, 5, 8
                )
        for i in range(360):
            dx, dy = self.r.uniform(-0.47, 0.47), self.r.uniform(-0.229, 0.229)
            h = 0.206 + 0.118 * (1 - abs(dx / 0.487)) + self.r.uniform(-0.032, 0.032)
            ellipsoid(
                p,
                (x + dx, y + dy, z + h),
                (0.031, 0.025, 0.028),
                self.paper if i % 4 else self.butter,
                4,
                6,
                451 + i,
            )
        self.label("pop", "POP  CORN", (x, y + 0.299, z + 0.095), 0.119, 0.852, self.paper, True)
        self.label("pop.front", "POP  CORN", (x, y - 0.299, z + 0.095), 0.119, 0.852, self.paper)
        for j in range(4):
            xx, yy = 0.716, 1.36 + 0.288 * j
            p.turned((xx, yy, z), [(0.084, 0), (0.111, 0.242)], self.paper, 24)
            for k in range(8):
                a = k * tau / 8
                p.panel(
                    [
                        offset((xx, yy, z), a - 0.191, 0.086),
                        offset((xx, yy, z), a + 0.191, 0.086),
                        offset((xx, yy, z), a + 0.191, 0.114, 0.246),
                        offset((xx, yy, z), a - 0.191, 0.114, 0.246),
                    ],
                    self.red,
                )
            for k in range(39):
                rr = 0.098 * self.r.random() ** 0.5
                ellipsoid(
                    p,
                    offset((xx, yy, z), k * 2.399, rr, 0.241 + 0.058 * (1 - rr / 0.10)),
                    (0.021, 0.023, 0.018),
                    self.butter if k % 3 else self.paper,
                    4,
                    6,
                    852 + k,
                )
        self.finish(p)
        p = self.part("Deco canopy with brass runners, twin fluted pendants", "matinee")
        for x1, y1 in ((-2.89, 4.62), (2.89, 4.62)):
            p.tube([(x1, y1, 3.166), (x1, y1, 3.474)], 0.019, self.brass, 12)
            for i in range(3):
                radius = 0.204 + 0.046 * i
                p.turned(
                    (x1, y1, 2.96 + 0.07 * i),
                    [(radius - 0.048, 0), (radius, 0.024), (radius, 0.065)],
                    self.light,
                    42,
                )
                p.turned((x1, y1, 3.02 + 0.07 * i), [(radius, 0.004), (radius, 0.018)], self.brass, 42)
            p.turned((x1, y1, 3.16), [(0.187, 0), (0.065, 0.049)], self.jade, 28)
        for j in range(3):
            for side in (-1, 1):
                p.box((side * (0.97 - 0.026 * j), 1.766, 2.47 + j * 0.035), (0.079, 1.93, 0.033), self.brass)
                p.box(
                    (0, 1.766 + side * (0.961 - 0.025 * j), 2.47 + j * 0.035),
                    (1.912 - 0.041 * j, 0.079, 0.033),
                    self.brass,
                )
        self.finish(p, 0.003)


def main():
    parser = argparse.ArgumentParser()
    for key in ("cache", "output", "receipt"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1 :])
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = "NONE"
    scene = bpy.context.scene
    scene.name = "Alder Creek | Harvest weekend"
    scene.unit_settings.system = "METRIC"
    export = collection(scene.collection, "Export")
    design = Harvest(export, Palette(args.cache))
    for fn in (design.street, design.garden, design.cafe, design.cinema):
        fn()
        print(fn.__name__, len(export.all_objects), flush=True)
    scene.camera = camera("Harvest lamps", (3.30, -11.85, 1.625), (9, 0, 2.51), 25)
    sun = bpy.data.lights.new("September haze", "SUN")
    sun.energy = 3.15
    obj = bpy.data.objects.new(sun.name, sun)
    scene.collection.objects.link(obj)
    obj.rotation_euler = (0.58, -0.55, -0.19)
    bpy.context.view_layer.update()
    deps = bpy.context.evaluated_depsgraph_get()
    keys = {}
    for obj in export.all_objects:
        key = obj["antId"]
        if key in keys:
            raise ValueError(key)
        evaluated = obj.evaluated_get(deps)
        mesh = evaluated.to_mesh()
        mesh.calc_loop_triangles()
        keys[key] = len(mesh.loop_triangles)
        evaluated.to_mesh_clear()
    args.receipt.parent.mkdir(parents=True, exist_ok=True)
    args.receipt.write_text(
        json.dumps({"triangles": keys, "boxes": design.boxes}, indent=2) + "\n", encoding="utf8"
    )
    bpy.ops.file.pack_all()
    bpy.ops.wm.save_as_mainfile(filepath=str(args.output.resolve()), compress=True)


if __name__ == "__main__":
    main()
