"""Alder Creek retail fittings, printed packaging and the Redbird lunch counter."""

import random
from math import sin, cos, tau, pi
from Surface import Part
from Stock import Stock
from CoachSurface import Shell, arc, samples


def rect(i, u, v):
    return ((i % 4 + 0.008 + 0.984 * u) / 4, (3 - i // 4 + 0.008 + 0.984 * v) / 4)


def paper_rect(p, i, bl, br, tr, tl, mat):
    p.panel([bl, br, tr, tl], mat, [rect(i, 0, 0), rect(i, 1, 0), rect(i, 1, 1), rect(i, 0, 1)])


def board(p, i, x, y, z, w, h, mat):
    paper_rect(
        p,
        i,
        (x - w / 2, y, z - h / 2),
        (x + w / 2, y, z - h / 2),
        (x + w / 2, y, z + h / 2),
        (x - w / 2, y, z + h / 2),
        mat,
    )


def ring(p, x, y, z, r, width, mat, n=36):
    p.tube([(x + r * cos(a), y + r * sin(a), z) for a in arc(n)], width, mat, 6)


class Detail:
    def __init__(self, col, palette, maps):
        self.maps = maps
        self.pal = palette
        self.col = col
        self.rng = random.Random(195903)
        self.stock = Stock(palette, maps)

        def finish(name, color, key):
            mat = palette.plain("Study " + name, color)
            maps.apply(mat, key, color)
            return mat

        self.printed = palette.plain("Study letterpress", (1, 1, 1), 0.744, 0, double=True)
        graph = self.printed.node_tree
        page = maps.texture(graph, maps.root / "shop-letterpress.png", 0)
        graph.links.new(page.outputs["Color"], graph.nodes.get("Principled BSDF").inputs["Base Color"])
        self.brass = finish("varnished brass", (0.63, 0.367, 0.108), "nickel")
        self.chrome = finish("bright polished trim", (0.796, 0.817, 0.823), "chrome")
        self.dark = finish("ebonised steel", (0.055, 0.057, 0.049), "brushed")
        self.aluminum = finish("worn brushed alloy", (0.432, 0.465, 0.441), "brushed")
        self.wood = finish("aged oak", (0.636, 0.491, 0.296), "timber")
        self.red = finish("fired vermilion", (0.44, 0.036, 0.012), "glaze")
        self.cream = finish("oyster stoneware", (0.87, 0.817, 0.66), "polish")
        self.green = finish("bottle enamel", (0.028, 0.126, 0.106), "glaze")
        self.milk = palette.plain("Study milk opal", (0.89, 0.782, 0.51), 0.359, 0.04, (0.582, 0.321, 0.129))
        self.jar = palette.plain("Study green bottle glass", (0.088, 0.238, 0.141), 0.137, 0.078, double=True)
        self.jar["antThinGlass"] = True
        self.jar.node_tree.nodes["Principled BSDF"].inputs["Alpha"].default_value = 0.176
        self.jar.diffuse_color = (0.088, 0.238, 0.141, 0.176)
        self.coffee = palette.plain("Study fresh espresso", (0.031, 0.012, 0.007), 0.147, 0.033)
        self.paper = finish("pulp stock", (0.839, 0.776, 0.605), "fabric")
        self.bottles = [
            palette.plain(f"Study syrup {i}", c, 0.161, 0.093)
            for i, c in enumerate(
                (
                    (0.091, 0.011, 0.004),
                    (0.016, 0.076, 0.038),
                    (0.377, 0.123, 0.011),
                    (0.615, 0.462, 0.26),
                    (0.041, 0.012, 0.004),
                    (0.409, 0.017, 0.009),
                    (0.714, 0.351, 0.012),
                    (0.103, 0.031, 0.011),
                )
            )
        ]
        for b in self.bottles:
            bsdf = b.node_tree.nodes["Principled BSDF"]
            bsdf.inputs["Coat Weight"].default_value = 0.69
            bsdf.inputs["Coat Roughness"].default_value = 0.097

    def bottle(self, p, x, y, z, h, kind, angle):
        # Spun glass, a separate liquid core, rolled shoulders and a crimped crown.
        r = h * (0.183 if kind in (3, 4, 7) else 0.145)
        profile = [
            (0.77, 0.005),
            (0.91, 0.014),
            (0.97, 0.032),
            (1, 0.05),
            (1, 0.085),
            (0.971, 0.101),
            (0.971, 0.484),
            (0.99, 0.546),
            (0.976, 0.6),
            (0.912, 0.664),
            (0.717, 0.729),
            (0.511, 0.784),
            (0.43, 0.828),
            (0.416, 0.908),
            (0.457, 0.927),
            (0.466, 0.951),
        ]
        p.turned((x, y, z), [(r * q, h * a) for q, a in profile], self.jar, 28)
        p.turned((x, y, z), [(r * q * 0.914, h * a) for q, a in profile[:11]], self.bottles[kind], 24)
        p.turned(
            (x, y, z),
            [
                (r * 0.479, h * 0.942),
                (r * 0.51, h * 0.955),
                (r * 0.518, h * 0.978),
                (r * 0.47, h * 0.996),
                (r * 0.35, h),
            ],
            self.brass if kind % 2 else self.aluminum,
            30,
        )
        label_r = r * 0.99
        for j in range(18):
            a, b = (angle + (0.13 + (k / 18 - 0.5) * 3.791) for k in (j, j + 1))

            def point(q, t):
                return (x + label_r * cos(q), y + label_r * sin(q), z + t * h)

            p.panel(
                [point(a, 0.134), point(b, 0.134), point(b, 0.549), point(a, 0.549)],
                self.printed,
                [
                    rect(kind, j / 18, 0),
                    rect(kind, (j + 1) / 18, 0),
                    rect(kind, (j + 1) / 18, 1),
                    rect(kind, j / 18, 1),
                ],
            )
        p.turned(
            (x, y, z + h * 0.821),
            [(0.453 * r, 0), (0.45 * r, 0.034 * h)],
            self.cream if kind % 2 else self.red,
            22,
        )

    def counter(self):
        p = Part("Soda fountain | glass syrups and letterpress labels", "silver.counter.syrup", 0.33)
        for j, z in enumerate((2.016, 2.519)):
            for i in range(28):
                if j and 11 <= i <= 17:
                    continue
                if i in (4, 9, 17, 23) and not j:
                    continue
                n = self.rng.choice((0, 1, 2, 3, 4, 7))
                y = 1.33 + 0.201 * i + self.rng.uniform(-0.024, 0.02)
                x = 4.914 + self.rng.uniform(-0.029, 0.104)
                self.bottle(
                    p, x, y, z, self.rng.uniform(0.216, 0.342), n, pi + 0.38 + self.rng.uniform(-0.98, 0.62)
                )
        p.finish(self.col)
        p = Shell("Two tone pedestal and channel stitched stools", "silver.counter.seams", 0.48)
        for i in range(5):
            x, y = 1.78, 1.97 + 1.04 * i
            for z, r, rim in ((0.596, 0.274, 0.0042), (0.652, 0.273, 0.0035), (0.03, 0.252, 0.004)):
                ring(p, x, y, z, r, rim, self.aluminum if z < 0.05 else self.red, 72)
            for j in range(22):
                a = tau * j / 22
                pos = (x + 0.202 * cos(a), y + 0.202 * sin(a), 0.043)
                p.roll(pos, (0, 0, 1), [(0, 0.006), (0.003, 0.006), (0.005, 0.003)], self.dark, 6, True)
            ring(p, x, y, 0.242, 0.171, 0.016, self.chrome, 56)
            for j in range(4):
                a = pi * 0.5 * j + 0.27
                p.tube(
                    [
                        (x + 0.052 * cos(a), y + 0.052 * sin(a), 0.284),
                        (x + 0.176 * cos(a), y + 0.176 * sin(a), 0.24),
                    ],
                    0.008,
                    self.aluminum,
                    10,
                )
        for z in (0.137, 0.184, 0.93):
            p.box((2.605, 4.113, z), (0.046, 5.601, 0.026), self.aluminum)
        for i in range(13):
            y = 1.393 + i * 0.451
            p.box((2.613, y, 0.501), (0.042, 0.022, 0.478), self.dark)
            p.box((2.591, y, 0.501), (0.008, 0.008, 0.461), self.aluminum)
        p.finish(self.col)
        p = Part("Cup service | folded menus and stainless dispensers", "silver.counter.place", 0.414)
        for i, y in enumerate((1.94, 2.97, 4.0, 5.03, 6.06)):
            z = 1.117
            if i != 2:
                x = 2.741
                p.box((x, y, z + 0.003), (0.305, 0.437, 0.006), self.paper)
                paper_rect(
                    p,
                    12,
                    (x - 0.151, y + 0.214, z + 0.0068),
                    (x - 0.151, y - 0.214, z + 0.0068),
                    (x + 0.151, y - 0.214, z + 0.0068),
                    (x + 0.151, y + 0.214, z + 0.0068),
                    self.printed,
                )
            if i == 0:
                continue
            x = 3.036
            for j in range(3):
                p.turned(
                    (x, y, z + j * 0.011),
                    [(0.069, 0), (0.117, 0.011), (0.126, 0.022), (0.118, 0.027), (0.075, 0.021)],
                    self.cream,
                    48,
                )
            if i != 3:
                self.cup(p, x, y, z + 0.044, self.rng.uniform(-1.8, 0.47))
            if i in (1, 4):
                xx = 3.512
                self.bottle(p, xx, y - 0.112, z, 0.227, 5, pi + 0.314)
                self.bottle(p, xx, y - 0.022, z, 0.20, 6, pi)
                p.box((xx, y + 0.132, z + 0.084), (0.149, 0.139, 0.167), self.chrome)
                p.box((xx - 0.076, y + 0.132, z + 0.084), (0.007, 0.118, 0.146), self.dark)
                for j in range(4):
                    p.box(
                        (xx - 0.08 - j * 0.002, y + 0.131, z + 0.087 + j * 0.004),
                        (0.003, 0.112, 0.107),
                        self.paper,
                    )
        p.turned(
            (3.572, 1.529, 1.117), [(0.067, 0), (0.082, 0.017), (0.085, 0.203), (0.075, 0.219)], self.red, 32
        )
        for j in range(28):
            a = 2.399963 * j
            d = 0.036 + 0.029 * cos(a * 3.74)
            u, v = d * cos(a), d * sin(a)
            p.tube(
                [(3.572 + u, 1.529 + v, 1.285), (3.572 + 1.42 * u, 1.529 + 1.42 * v, 1.44 + 0.033 * sin(j))],
                0.004,
                self.paper if j % 3 else self.red,
                7,
            )
        for i, y in enumerate((1.60, 4.10, 6.60)):
            self.cup(p, -3.578, y - 0.167, 0.853, -1.07)
            if i != 1:
                self.cup(p, -3.274, y + 0.212, 0.853, 1.82)
            self.bottle(p, -4.273, y + 0.14, 0.852, 0.193, 5, 0)
        # Nickel bead, holddown clips and scallops around the cake stand.
        ring(p, 3.16, 2.07, 1.371, 0.228, 0.004, self.chrome, 72)
        p.turned(
            (3.16, 2.07, 1.376),
            [(0.157, 0), (0.189, 0.005), (0.196, 0.008), (0.189, 0.013), (0.145, 0.012)],
            self.paper,
            64,
        )
        p.finish(self.col)
        self.stock.place("silver.counter.cake", "strawberry_chocolate_cake", (3.16, 2.07, 1.388), 0.319, -0.83)
        self.stock.place("silver.counter.cake", "croissant", (2.896, 4.969, 1.139), 0.179, 0.57)
        self.stock.flush(self.col, "silver.counter.cake", "Cherry chocolate gateau and croissant")
        # Brushed tap collars, a tubing rail and day receipts by the register.
        p = Part("Ribbed fountain rail and chrome trim", "silver.counter.rail", 0.78)
        for j in range(5):
            y = 3.71 + 0.17 * j
            for h in (1.361, 1.433, 1.51):
                ring(p, 4.715, y, h, 0.057, 0.006, self.chrome, 28)
            p.tube([(4.407, y, 1.317), (4.407, y, 1.342)], 0.022, self.chrome, 16)
        for yy in (1.49, 6.91):
            p.tube([(4.484, yy, 1.319), (4.484, yy, 1.887)], 0.015, self.chrome)
        p.tube([(4.484, 1.492, 1.888), (4.484, 6.915, 1.888)], 0.023, self.brass)
        for i in range(3):
            x, y, z = 3.51, 3.65, 1.118 + i * 0.010
            p.box((x, y, z + 0.004), (0.29, 0.374, 0.008), self.paper)
        paper_rect(
            p,
            15,
            (x - 0.14, y + 0.185, z + 0.009),
            (x - 0.14, y - 0.185, z + 0.009),
            (x + 0.14, y - 0.185, z + 0.009),
            (x + 0.14, y + 0.185, z + 0.009),
            self.printed,
        )
        p.finish(self.col)

        self.service()

    def service(self):
        p = Shell("Twin urns | steam taps and ribbed coffee station", "silver.counter.coffee", 0.4)
        # The taps live on the back worktop, not the guest side.
        for y in (2.08, 3.25):
            x = 4.66
            p.turned((x, y, 1.48), [(0.067, 0), (0.087, 0.008), (0.086, 0.019), (0.041, 0.031)], self.dark, 32)
            p.turned((x, y, 1.51), [(0.028, 0), (0.036, 0.022), (0.014, 0.03)], self.brass, 24)
            for z, r in ((1.0, 0.153), (1.053, 0.157), (1.352, 0.145), (1.399, 0.177), (1.438, 0.166)):
                ring(p, x, y, z, r, 0.007, self.chrome, 48)
            p.roll(
                (4.512, y, 1.298),
                (-1, 0, 0),
                [(0, 0.066), (0.018, 0.072), (0.03, 0.067), (0.032, 0.053)],
                self.brass,
                40,
                True,
            )
            p.roll((4.479, y, 1.298), (-1, 0, 0), [(0, 0.054), (0.003, 0.054)], self.cream, 40, True)
            for j in range(17):
                a = -2.29 + j * 0.286
                p.tube(
                    [(4.474, y + sin(a) * r, 1.298 + cos(a) * r) for r in (0.043, 0.051)], 0.0015, self.dark, 5
                )
            p.tube([(4.472, y, 1.298), (4.472, y - 0.016, 1.329)], 0.0023, self.red, 6)
            p.tube(
                [
                    (4.567, y - 0.108, 1.061),
                    (4.502, y - 0.108, 1.078),
                    (4.502, y - 0.108, 1.357),
                    (4.575, y - 0.108, 1.389),
                ],
                0.009,
                self.brass,
                9,
            )
            p.tube([(4.43, y, 1.154), (4.394, y, 1.19), (4.394, y, 1.253)], 0.009, self.aluminum, 9)
            p.turned(
                (4.394, y, 1.23),
                [(0.017, 0), (0.021, 0.048), (0.014, 0.065)],
                self.red if y > 3 else self.dark,
                16,
            )
            for side in (-1, 1):
                p.tube(
                    [
                        (x, y + side * 0.141, 1.314),
                        (x, y + side * 0.209, 1.321),
                        (x, y + side * 0.21, 1.162),
                        (x, y + side * 0.145, 1.157),
                    ],
                    0.014,
                    self.dark,
                    10,
                )
        p.box((4.777, 2.718, 0.987), (0.614, 3.02, 0.027), self.aluminum)
        p.box((4.777, 5.33, 1.406), (0.515, 1.381, 0.045), self.chrome)
        for j in range(23):
            p.box((4.433, 4.741 + 0.057 * j, 1.2), (0.016, 0.017, 0.224), self.dark)
        for i in range(5):
            yy = 4.868 + i * 0.232
            p.roll(
                (4.431, yy, 1.056), (-1, 0, 0), [(0, 0.041), (0.021, 0.044), (0.048, 0.037)], self.dark, 20, True
            )
            p.box((4.379, yy, 1.071), (0.012, 0.004, 0.032), self.cream)
        for j in range(4):
            xx = 4.7 + self.rng.uniform(-0.05, 0.063)
            yy = 4.91 + j * 0.29
            count = (8, 5, 7, 6)[j]
            for i in range(count):
                z = 1.431 + i * 0.017
                p.turned(
                    (xx, yy, z),
                    [(0.067, 0), (0.093, 0.01), (0.121, 0.025), (0.125, 0.029), (0.120, 0.032), (0.081, 0.019)],
                    self.cream,
                    32,
                )
                ring(p, xx, yy, z + 0.028, 0.124, 0.0018, self.green)
            if j % 2:
                self.cup(p, xx, yy, z + 0.021, 0.62 * j)
        for y in (1.524, 2.661, 6.481):
            for j in range(3):
                self.cup(p, 4.626 + 0.011 * j, y, 1.0 + 0.066 * j, 2.06 + 0.294 * j)
        p.finish(self.col, 0.0013)
        # Separate vinyl panels turn the previously flat aisle ends into piped upholstery.
        p = Part("Tuck and roll booth piping and end badges", "silver.counter.welt", 0.47)
        pad = self.pal.plain("Study burgundy tuck", (0.254, 0.022, 0.013), 0.55)
        self.maps.apply(pad, "leather", (0.256, 0.024, 0.014))
        for y in (1.60, 4.10, 6.60):
            for side in (-1, 1):
                by = y + side * 0.77
                back = by + side * 0.27
                for j in range(12):
                    xx = -3.77 + (j - 5.5) * 0.189
                    # Continuous rolled ridges between the channels.
                    for k in range(8):

                        def at(s, h):
                            u = (s / 8 - 0.5) * pi
                            v, d = ((0.628, -0.135), (1.17, -0.057), (1.247, -0.035), (1.295, -0.006))[h]
                            return (xx + 0.094 * sin(u), back + side * (d - 0.023 * cos(u)), v)

                        for h in range(3):
                            corners = [at(k, h), at(k + 1, h), at(k + 1, h + 1), at(k, h + 1)]
                            p.panel(corners if side > 0 else corners[::-1], pad)
                x = -2.586
                p.tube(
                    [
                        (x, by + side * t, z)
                        for t, z in (
                            (-0.269, 0.45),
                            (-0.32, 0.489),
                            (-0.293, 0.569),
                            (-0.248, 0.625),
                            (0.11, 0.634),
                            (0.21, 1.206),
                            (0.246, 1.295),
                            (0.304, 1.318),
                            (0.366, 1.278),
                            (0.391, 1.21),
                            (0.322, 0.573),
                            (0.274, 0.454),
                        )
                    ],
                    0.006,
                    self.cream,
                    10,
                )
                for zz in (0.272, 0.319, 0.366):
                    p.tube([(x + 0.01, by - 0.219, zz), (x + 0.01, by + 0.219, zz)], 0.006, self.dark, 8)
                p.box((x + 0.014, by, 0.308), (0.017, 0.123, 0.123), self.red)
                for j in (-1, 0, 1):
                    p.box((x + 0.024, by, 0.307 + j * 0.018), (0.004, 0.092 - abs(j) * 0.029, 0.009), self.cream)
        p.finish(self.col)

    def cup(self, p, x, y, z, a):
        p.turned(
            (x, y, z),
            [
                (0.035, 0),
                (0.04, 0.009),
                (0.047, 0.019),
                (0.051, 0.059),
                (0.052, 0.084),
                (0.053, 0.089),
                (0.05, 0.092),
                (0.046, 0.088),
                (0.043, 0.072),
                (0.042, 0.054),
            ],
            self.cream,
            36,
        )
        ring(p, x, y, z + 0.083, 0.052, 0.0019, self.green, 36)
        p.turned((x, y, z + 0.078), [(0.046, 0), (0.046, 0.0009)], self.coffee, 32)
        p.tube(
            [
                (
                    x + (0.045 + 0.038 * sin(t)) * cos(a),
                    y + (0.045 + 0.038 * sin(t)) * sin(a),
                    z + 0.052 + 0.029 * cos(t),
                )
                for t in samples(0, pi, 17)
            ],
            0.0065,
            self.cream,
            10,
        )
