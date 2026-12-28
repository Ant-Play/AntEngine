"""Lay out original lettering and illustrated wrappers for the town's shared print atlas."""

from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
import sys
import numpy as np

ROOT = Path(__file__).resolve().parent
FONTS = ROOT.parent / "Fonts"


def make(output):
    atlas = Image.new("RGB", (2048, 2048), "#dad0b0")
    paper = "#e6cf99"
    cream = "#f9e9c3"
    scarlet = "#9e291c"
    blue = "#224751"
    ink = "#192d2d"
    mustard = "#de9928"
    a = d = None

    def cell(i, color):
        nonlocal a, d
        a = Image.new("RGB", (512, 512), color)
        d = ImageDraw.Draw(a)

    def paste(i):
        atlas.paste(a, (512 * (i % 4), 512 * (i // 4)))

    def font(s, script=False):
        return ImageFont.truetype(str(FONTS / ("Lobster-Regular.ttf" if script else "BebasNeue-Regular.ttf")), s)

    def text(t, y, h, c, script=False, x=256, w=462):
        f = font(h, script)
        l, t0, r, b = f.getbbox(t)
        if r - l > w:
            f = font(int(h * w / (r - l)), script)
            l, t0, r, b = f.getbbox(t)
        d.text((x - (l + r) * 0.5, y - (t0 + b) * 0.5), t, fill=c, font=f)

    def badge(y, c):
        x = 256
        d.line((87, y, 211, y), fill=c, width=3)
        d.line((301, y, 425, y), fill=c, width=3)
        for j in (-1, 0, 1):
            d.polygon(
                [(x + j * 24, y - 13), (x + 8 + j * 24, y), (x + j * 24, y + 13), (x - 8 + j * 24, y)], fill=c
            )

    for i, (title, caption, small, bg, c, border) in enumerate(
        [
            ("Redbird", "CHERRY COLA", "PURE CANE SUGAR", scarlet, cream, mustard),
            ("Spruce", "GINGER ALE", "BOTANICAL SYRUP", blue, cream, mustard),
            ("Sierra", "LEMON FIZZ", "PRESSED IN CALIFORNIA", mustard, ink, cream),
            ("Lucille", "VANILLA CREAM", "NATURAL VANILLA", cream, scarlet, ink),
            ("Crescent", "SARSAPARILLA", "FOUNTAIN SYRUP", ink, paper, scarlet),
            ("Hearth", "TOMATO KETCHUP", "RIPE RED TOMATOES", cream, scarlet, blue),
            ("Valley", "YELLOW MUSTARD", "STONE GROUND", mustard, ink, scarlet),
            ("Walnut", "MALT EXTRACT", "COLD BREW COFFEE", "#462a22", cream, mustard),
        ]
    ):
        cell(i, bg)
        for inset, weight in ((14, 7), (26, 2)):
            d.rounded_rectangle((inset, inset, 511 - inset, 511 - inset), radius=54, outline=border, width=weight)
        text("A L D E R   C R E E K", 65, 35, c)
        badge(110, border)
        text(title, 190, 139, c, True, w=432)
        text(caption, 306, 76, c, w=429)
        d.line((87, 359, 425, 359), fill=border, width=3)
        text(small, 396, 35, c)
        text("BOTTLED  LOCALLY   /   NET  12  FL  OZ", 450, 25, c)
        paste(i)
    for i, (name, price, by) in enumerate(
        [
            ("Jonagold", "39¢", "ORCHARD APPLES"),
            ("Gala", "45¢", "LOCAL FARM"),
            ("Bananas", "29¢", "FRESH TODAY"),
            ("Lemons", "35¢", "SIERRA VALLEY"),
        ],
        8,
    ):
        cell(i, cream)
        d.rectangle((15, 23, 496, 490), outline=scarlet, width=8)
        text(name, 116, 127, scarlet, True)
        text(price, 301, 253, ink, w=306, x=217)
        text("LB", 347, 72, ink, x=406)
        text(by, 450, 43, scarlet)
        paste(i)
    for i, menu in enumerate([True, False], 12):
        cell(i, cream if menu else "#273632")
        bg = scarlet if menu else "#f4dc9a"
        fg = ink if menu else "#f1e7cf"
        d.rectangle((13, 13, 499, 499), outline=bg, width=6)
        text("Redbird" if menu else "Marigold", 70, 86, bg, True)
        text("ALL DAY BREAKFAST" if menu else "FROM THE OVEN", 142, 43, fg)
        for n, (dish, cost) in enumerate(
            (
                [
                    ("CHERRY PIE", "4.50"),
                    ("SHORT STACK", "6.25"),
                    ("COFFEE", "2.00"),
                    ("SUNNY SIDE UP", "4.50"),
                    ("FLOAT", "3.50"),
                ]
                if menu
                else [
                    ("CROISSANT", "2.75"),
                    ("CARROT CAKE", "4.50"),
                    ("BUTTER ROLL", "1.75"),
                    ("BERRY SLICE", "4.25"),
                    ("ESPRESSO", "2.50"),
                ]
            )
        ):
            y = 185 + n * 49
            d.text((59, y), dish, font=font(34), fill=fg)
            d.text((394, y), cost, font=font(34), fill=bg)
            d.line((254, y + 26, 374, y + 26), fill=fg, width=1)
        badge(459, bg)
        paste(i)
    cell(14, "#173739")
    text("LOCAL", 112, 133, cream)
    text("Grown", 274, 165, mustard, True)
    text("F A R M   F R E S H", 421, 51, cream)
    paste(14)
    cell(15, cream)
    text("The Valley Post", 58, 67, ink, True)
    d.line((34, 99, 478, 99), fill=ink, width=7)
    text("HARVEST  WEEKEND", 145, 68, ink)
    for column in range(3):
        for r in range(29):
            left = 36 + column * 152
            d.line((left, 198 + r * 10, left + 124 - r % 4 * 3, 198 + r * 10), fill=ink, width=3)
    paste(15)
    rng = np.random.default_rng(1922)
    noise = rng.normal(0.96, 0.025, (2048, 2048, 1)).astype("f")
    image = Image.fromarray(np.clip(np.asarray(atlas) * noise, 0, 255).astype(np.uint8))
    output.parent.mkdir(exist_ok=True, parents=True)
    image.save(output)


if __name__ == "__main__":
    make(Path(sys.argv[1]))
