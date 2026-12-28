"""Original screen-print separations for the foothill panorama and the Orpheum lobby poster."""

import math
import random
from xml.sax.saxutils import escape

import numpy as np

from TownMaterials import png


class Print:
    def __init__(self, w, h, scale):
        self.w, self.h, self.scale = w, h, scale
        self.dot = np.zeros((h * scale, w * scale, 3), dtype=np.uint8)
        self.paths = []

    def polygon(self, color, points):
        self.paths.append('<polygon fill="' + color + '" points="' + ' '.join(f"{x:.2f},{y:.2f}" for x, y in points) + '"/>')
        rgb = bytes.fromhex(color[1:])
        coords = np.asarray(points) * self.scale
        first = max(0, math.floor(coords[:, 1].min()))
        last = min(len(self.dot), math.ceil(coords[:, 1].max()))
        edges = list(zip(coords, np.roll(coords, -1, axis=0)))
        for row in range(first, last):
            y = row + .5
            hits = sorted(a[0] + (y - a[1]) * (b[0] - a[0]) / (b[1] - a[1])
                          for a, b in edges if min(a[1], b[1]) <= y < max(a[1], b[1]))
            for left, right in zip(hits[::2], hits[1::2]):
                x1 = max(0, math.ceil(left - .5))
                x2 = min(self.dot.shape[1], math.ceil(right - .5))
                if x1 < x2:
                    self.dot[row, x1:x2] = tuple(rgb)

    def rect(self, color, x, y, w, h):
        self.polygon(color, [(x, y), (x + w, y), (x + w, y + h), (x, y + h)])

    def oval(self, color, x, y, rx, ry):
        self.polygon(color, [(x + rx * math.cos(a * math.tau / 54), y + ry * math.sin(a * math.tau / 54)) for a in range(54)])

    def line(self, color, points, width):
        for (x, y), (ex, ey) in zip(points, points[1:]):
            length = math.hypot(ex - x, ey - y)
            if not length:
                continue
            dx, dy = -(ey - y) * width / (length * 2), (ex - x) * width / (length * 2)
            self.polygon(color, [(x - dx, y - dy), (ex - dx, ey - dy), (ex + dx, ey + dy), (x + dx, y + dy)])

    def save(self, name, directory, title):
        svg = directory / (name + ".svg")
        svg.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.w}" height="{self.h}" viewBox="0 0 {self.w} {self.h}">\n'
                       f'<title>{escape(title)}</title>\n<g transform="translate(0 {self.h}) scale(1 -1)">\n' +
                       "\n".join(self.paths) + "\n</g>\n</svg>\n", encoding="utf-8")
        dots = self.dot.reshape(self.h, self.scale, self.w, self.scale, 3).mean(axis=(1, 3))
        grain = np.random.default_rng(1952).normal(0, 2.4, (self.h, self.w, 1))
        png(directory / (name + ".png"), np.clip(dots + grain, 0, 255).astype(np.uint8))


def foothills(directory):
    p = Print(1440, 480, 2)
    p.rect("#e5c98a", 0, 0, 1440, 480)
    p.oval("#ebb35f", 1085, 336, 115, 115)
    for k in range(5):
        x = 109 + k * 261
        p.oval("#efdaaa", x, 388 + k % 2 * 36, 75, 5.5)
        p.oval("#efdaaa", x - 38, 384 + k % 2 * 36, 41, 7.0)
    p.polygon("#9bada5", [(0, 0), (1440, 0), (1440, 251), (1312, 289), (1251, 274), (1164, 340), (1123, 311),
        (1058, 356), (1004, 318), (943, 331), (815, 273), (719, 285), (659, 313), (535, 254), (447, 317), (423, 309),
        (357, 351), (309, 322), (256, 340), (128, 263), (29, 290), (0, 274)])
    p.polygon("#719394", [(0, 0), (1440, 0), (1440, 274), (1338, 223), (1243, 242), (1150, 218), (1069, 273),
        (934, 205), (889, 242), (786, 202), (694, 247), (610, 209), (538, 278), (492, 263), (446, 282),
        (376, 247), (319, 271), (246, 221), (152, 251), (0, 190)])
    p.polygon("#476d67", [(0, 0), (1440, 0), (1440, 237), (1356, 204), (1259, 210), (1151, 169), (1046, 185),
        (940, 156), (861, 167), (733, 133), (618, 147), (534, 132), (418, 168), (357, 159), (235, 204), (81, 203), (0, 255)])
    p.polygon("#ba9a5b", [(0, 0), (1440, 0), (1440, 174), (1316, 150), (1129, 156), (984, 129), (825, 141),
        (706, 119), (549, 133), (421, 112), (290, 149), (179, 116), (0, 145)])
    p.polygon("#a9c4b4", [(270, 0), (971, 0), (1030, 30), (918, 55), (718, 67), (652, 83), (735, 97), (908, 106),
        (966, 116), (904, 123), (743, 122), (852, 117), (837, 112), (691, 103), (575, 87), (568, 77), (754, 53), (835, 30), (690, 22)])
    p.polygon("#dcd4a2", [(438, 0), (722, 0), (812, 30), (701, 48), (649, 55), (739, 36), (600, 22)])
    p.polygon("#34594e", [(0, 0), (312, 0), (448, 31), (349, 54), (321, 82), (172, 84), (0, 130)])
    p.polygon("#34594e", [(997, 0), (1440, 0), (1440, 112), (1289, 102), (1214, 72), (1127, 49)])
    rng = random.Random(34)
    for i in range(122):
        x = rng.uniform(0, 1440)
        y = 134 + 17 * math.cos(x * .016)
        h = rng.uniform(4, 14)
        p.polygon("#58786c", [(x - h * .25, y), (x, y + h), (x + h * .30, y), (x, y + 2)])
    for x, y, s in ((1098, 133, 1), (1137, 135, .76), (1175, 136, .7), (1199, 137, .56)):
        p.rect("#ead5a8", x, y, 23 * s, 15 * s)
        p.polygon("#a65c45", [(x - 3 * s, y + 15 * s), (x + 11 * s, y + 25 * s), (x + 26 * s, y + 15 * s)])
        p.rect("#50675e", x + 8 * s, y, 5 * s, 10 * s)
    p.rect("#654d3a", 325, 86, 643, 10)
    for x in range(336, 960, 29):
        bottom = 46 + 17 * math.cos(x * .016)
        p.line("#685744", [(x, bottom), (x + 1, 87)], 4)
        p.line("#685744", [(x, bottom), (x + 29, 86)], 2.8)
    p.rect("#51483a", 527, 102, 134, 18)
    for k in range(3):
        p.rect("#9c684c", 438 + k * 30, 100, 26, 16)
        p.rect("#594e40", 436 + k * 30, 116, 30, 3)
    p.rect("#493e35", 652, 99, 40, 23)
    p.rect("#493e35", 686, 116, 7, 15)
    for j in range(12):
        p.oval("#52483a", 536 + j * 13, 99, 4, 4)
    for j in range(7):
        p.oval("#d6ca9f", 689 - j * 7, 137 + j * 4, 7 + j * 2, 3 + j * .7)
    for x, y, h in ((38, 73, 163), (96, 73, 123), (172, 72, 91), (1304, 58, 101), (1362, 64, 146), (1418, 66, 115)):
        p.rect("#384c40", x - 2, y, 5, h)
        for k in range(5):
            half = (5 - k) * h * .048
            p.polygon("#3b5749", [(x - half, y + h * k * .16), (x - 3, y + h * (k * .14 + .4)),
                                   (x + h * .04, y + h * (k * .14 + .46)), (x + half, y + h * k * .16 - 1)])
    for i in range(32):
        x = rng.choice([rng.uniform(0, 270), rng.uniform(1200, 1440)])
        y = rng.uniform(2, 37)
        p.line("#82905c", [(x, y), (x + 3, y + 9), (x + 7, y + 14)], 1.4)
        p.oval("#d79050", x + 7, y + 14, 3.3, 2.4)
    p.save("FoothillLimited", directory, "The Foothill Limited over Alder Creek")


def westward(directory):
    p = Print(560, 800, 2)
    p.rect("#e0b477", 0, 0, 560, 800)
    p.oval("#ea8a4a", 369, 510, 123, 123)
    p.polygon("#c07b52", [(0, 0), (560, 0), (560, 435), (485, 470), (422, 454), (337, 552), (306, 540),
                          (278, 505), (241, 529), (148, 426), (79, 457), (0, 426)])
    p.polygon("#556f74", [(0, 0), (560, 0), (560, 363), (509, 359), (416, 411), (368, 372), (272, 412),
                          (166, 353), (104, 374), (0, 309)])
    p.polygon("#384d55", [(0, 0), (560, 0), (560, 302), (458, 274), (361, 314), (283, 287), (167, 304), (0, 255)])
    p.polygon("#bd8051", [(0, 0), (560, 0), (560, 218), (438, 185), (289, 206), (176, 191), (0, 210)])
    p.polygon("#ded3a1", [(79, 0), (346, 0), (293, 67), (318, 116), (355, 146), (306, 170), (322, 190),
                          (292, 179), (271, 162), (309, 144), (268, 119), (215, 73)])
    # Mountain and foreground conifers are cut as three successive ink plates.
    for x, y, h in ((32, 141, 279), (77, 141, 198), (125, 148, 137), (431, 142, 148), (502, 116, 245), (545, 123, 315)):
        p.rect("#303d3d", x - 2.8, y, 5.6, h)
        for k in range(6):
            half = (6 - k) * h * .046
            p.polygon("#354946", [(x - half, y + h * k * .13), (x + 1, y + h * (.41 + k * .115)), (x + half, y + h * k * .13)])
    p.polygon("#343d3b", [(0, 0), (560, 0), (560, 59), (411, 70), (319, 82), (238, 64), (133, 95), (0, 83)])
    p.save("LongWayWest", directory, "The Long Way West theatrical key art")
