"""Shop interiors, pastry cases, orchard crates and manufactured street details."""

from math import sin, pi
from Surface import Part
from MarketRow import SHOPS
from Props import board, ring
from Automobile import optics


def shops(d):
    rng = d.rng
    stock = d.stock
    p = Part("Marigold | slatted counters and grocer shelves", "silver.shop.fixtures", 1.582)
    trim = Part("Marigold | glass runners, lamp sockets and brass door seals", "silver.shop.trim", 0.82)
    milk = d.pal.plain("Study frosted ribbed lamp", (0.785, 0.635, 0.399), 0.219, 0.013, (1.622, 1.063, 0.477))
    for no, shop in enumerate(SHOPS[:2]):
        x, w = shop.center, shop.width
        # Recessed return walls and striped casework behind the outer retail vitrine.
        for side in (-1, 1):
            p.box((x + side * (w / 2 - 0.222), 1.977, 1.397), (0.22, 3.29, 2.883), d.wood)
        p.box((x, 1.915, -0.044), (w, 3.331, 0.12), d.wood)
        p.box((x, 1.92, 2.821), (w, 3.333, 0.071), d.cream)
        p.box((x, 3.34, 1.226), (w, 0.048, 2.907), d.wood)
        for i in range(23):
            u = x + w * ((i + 0.5) / 23 - 0.5)
            p.box((u, 3.29, 1.423), (w / 23 - 0.008, 0.054, 2.806), d.green if no else d.red)
        p.box((x, 2.43, 0.509), (w * 0.821, 0.64, 0.966), d.wood)
        p.box((x, 2.42, 1.014), (w * 0.834, 0.761, 0.103), d.cream)
        for i in range(18):
            u = x + w * 0.842 * ((i + 0.5) / 18 - 0.5)
            p.box((u, 2.121, 0.485), (0.205, 0.068, 0.715), d.green)
            p.box((u, 2.084, 0.485), (0.139, 0.021, 0.597), d.wood)
        for bay in (-1, 0, 1):
            u = x + bay * w / 3
            for c in (-1, 1):
                trim.box((u + c * w / 6 * 0.891, 0.186, 1.557), (0.041, 0.097, 1.816), d.dark)
            for z in (0.831, 1.421, 2.389):
                trim.box((u, 0.215, z), (w / 3 - 0.27, 0.054, 0.019), d.brass)
            # Milk-glass pendants placed above the working counter.
            v = 1.971
            trim.tube([(u, v, 2.38), (u, v, 2.81)], 0.009, d.dark, 8)
            trim.turned(
                (u, v, 2.16),
                [(0.137, 0), (0.179, 0.042), (0.183, 0.108), (0.122, 0.196), (0.053, 0.219)],
                milk,
                26,
            )
            for h, r in ((0.064, 0.183), (0.12, 0.178), (0.21, 0.079)):
                ring(trim, u, v, 2.16 + h, r, 0.006, d.brass, 28)
            if bay == 0:
                p.box((u, 3.116, 1.967), (0.915, 0.089, 1.083), d.wood)
                board(p, 14 if no else 13, u, 3.064, 1.966, 0.843, 1.027, d.printed)
                # Petite cash register with keys and a ribbed drawer.
                p.box((u - 0.141, 2.261, 1.126), (0.427, 0.291, 0.102), d.dark)
                p.box((u - 0.141, 2.33, 1.259), (0.41, 0.154, 0.194), d.aluminum)
                for j in range(7):
                    p.box((u - 0.311 + 0.054 * j, 2.207, 1.182), (0.039, 0.044, 0.032), d.cream)
                continue
            for j in range(3):
                z = 1.308 + j * 0.452
                p.box((u, 3.064, z), (w / 3 - 0.33, 0.426, 0.05), d.wood)
                trim.box((u, 2.851, z), (w / 3 - 0.325, 0.022, 0.023), d.brass)
                for col in range(7):
                    xx = u + (col - 3) * 0.188
                    if j == 1 and col % 4 == 1:
                        continue
                    if not no:
                        stock.place(
                            "silver.shop.bread",
                            "croissant",
                            (xx, 3.025, z + 0.027),
                            0.159,
                            rng.uniform(-0.29, 0.22),
                        )
                    else:
                        d.bottle(
                            p,
                            xx,
                            2.958,
                            z + 0.026,
                            rng.uniform(0.168, 0.293),
                            (j + col) % 5,
                            -1.57 + rng.uniform(-0.516, 0.661),
                        )
            # Printed ticket per shelf and grooved runners on the front case.
            for k in range(3):
                vx = u + (k - 1) * 0.414
                p.box((vx, 0.17, 0.779), (0.182, 0.012, 0.067), d.brass)
                board(p, (k + 8) % 4 + 8 if no else 13, vx, 0.16, 0.779, 0.174, 0.059, d.printed)
            if not no:
                for n in (-1, 0, 1):
                    vx = u + 0.412 * n
                    # Stands occupy the old shelf anchors in MarketRow.bakery_display.
                    top = 1.45 - 0.029 + (0.094 if n else 0.155)
                    cake = "carrot_cake" if (n + int(bay > 0)) % 2 == 0 else "strawberry_chocolate_cake"
                    stock.place(
                        "silver.shop.cakes",
                        cake,
                        (vx, 0.401, top),
                        0.269 + rng.random() * 0.041,
                        rng.uniform(-3, 3),
                    )
                    for j in range(3):
                        for row in range(2):
                            stock.place(
                                "silver.shop.bread",
                                "croissant",
                                (u + 0.435 * n + 0.18 * (row - 0.5), 0.281 + 0.11 * j, 0.866),
                                0.163,
                                rng.uniform(-0.13, 0.13) + pi * (row % 2),
                            )
            else:
                for row in range(2):
                    z = 0.826 + 0.59 * row
                    for k in range(7):
                        xx = u + 0.184 * (k - 3)
                        if k in (1, 5):
                            stock.place("silver.shop.crates", "wooden_crate_01", (xx, 0.407, z), 0.247, -0.035)
                        else:
                            d.bottle(
                                p,
                                xx,
                                0.318,
                                z,
                                rng.uniform(0.216, 0.336),
                                rng.randrange(5),
                                -1.48 + rng.uniform(-0.46, 0.46),
                            )
        for j in (-1, 1):
            panelx = x + j * shop.width / 3
            for k in (-1, 1):
                xx = panelx + k * 0.63
                trim.tube([(xx, 0.132, 1.934), (xx, 0.138, 2.48)], 0.005, d.brass, 6)
            trim.box((panelx, 0.144, 2.321), (1.339, 0.012, 0.038), d.brass)
    p.finish(d.col, 0.003)
    trim.finish(d.col)
    stock.flush(d.col, "silver.shop.bread", "Handmade butter croissants")
    stock.flush(d.col, "silver.shop.cakes", "Marigold | carrot cakes and berry gateaux")
    stock.flush(d.col, "silver.shop.crates", "Little produce crates")
    p = Part("Valley Market | printed fruit signs and basket slats", "silver.shop.prices", 0.7)
    for i, x in enumerate((3.418, 4.202, 6.886, 7.654)):
        board(p, 8 + i, x, -0.6765, 0.72, 0.221, 0.113, d.printed)
        for j in range(5):
            p.box((x, -0.605, 0.843 - 0.084 * j), (0.654, 0.034, 0.069), d.wood)
        for k in (-1, 1):
            for h in range(5):
                p.tube(
                    [(x + 0.282 * k, -0.632, 0.197 + 0.143 * h), (x + 0.282 * k, -0.645, 0.197 + 0.143 * h)],
                    0.007,
                    d.brass,
                    8,
                )
        if i == 2:
            for j in range(2):
                for k in range(3):
                    stock.place(
                        "silver.shop.groceries",
                        "bananas",
                        (x + (k - 1) * 0.205, -0.321 + (j - 0.5) * 0.228, 0.871),
                        0.219,
                        rng.uniform(-0.42, 0.36),
                        variant=0,
                    )
        else:
            for row in range(5):
                for k in range(6):
                    j = x + (k - 2.5) * 0.098 + 0.01 * sin(row * 2.73) + rng.uniform(-0.009, 0.008)
                    y = -0.32 + (row - 2) * 0.096 + rng.uniform(-0.007, 0.007)
                    span = rng.uniform(0.093, 0.106)
                    h = 0.868 + (0.017 if k % 2 else 0.002)
                    stock.place(
                        "silver.shop.groceries",
                        "lemon" if i == 3 else "food_apple_01",
                        (j, y, h),
                        span,
                        rng.uniform(-pi, pi),
                        tilt=(rng.uniform(-0.39, 0.597), rng.uniform(-0.33, 0.39)),
                    )
    p.finish(d.col)
    stock.flush(d.col, "silver.shop.groceries", "Gala apples, bananas and lemons")
    optics(d)
