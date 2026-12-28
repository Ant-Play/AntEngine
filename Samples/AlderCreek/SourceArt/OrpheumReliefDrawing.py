"""The hand-laid Art Deco design and its cast surface, in normalized plaque coordinates."""

from pathlib import Path

import bpy
import numpy as np

from TownMaterials import tile_noise


def smooth(low, high, values):
    values = np.clip((values - low) / (high - low), 0, 1)
    return values * values * (3 - 2 * values)


def blur(field, passes):
    for _ in range(passes):
        field = .5 * field + .125 * (np.roll(field, 1, 0) + np.roll(field, -1, 0) +
                                     np.roll(field, 1, 1) + np.roll(field, -1, 1))
    return field


def sample(field, u, v):
    x = np.clip(u, 0, 1) * (field.shape[1] - 1)
    y = np.clip(v, 0, 1) * (field.shape[0] - 1)
    xi, yi = x.astype(np.int32), y.astype(np.int32)
    xf, yf = (x - xi).astype(np.float32), (y - yi).astype(np.float32)
    right = np.minimum(xi + 1, field.shape[1] - 1)
    upper = np.minimum(yi + 1, field.shape[0] - 1)
    lower_sample = field[yi[:, None], xi] * (1 - xf) + field[yi[:, None], right] * xf
    upper_sample = field[upper[:, None], xi] * (1 - xf) + field[upper[:, None], right] * xf
    return lower_sample * (1 - yf[:, None]) + upper_sample * yf[:, None]


class Drawing:
    def __init__(self, size):
        self.axis = np.linspace(0, 1, size, dtype=np.float32)
        self.u, self.v = self.axis[None, :], self.axis[:, None]
        self.shape = (size, size)

    def rectangle(self, center, half, corner):
        x = abs(self.u - center[0]) - half[0] + corner
        y = abs(self.v - center[1]) - half[1] + corner
        return np.hypot(np.maximum(x, 0), np.maximum(y, 0)) + np.minimum(np.maximum(x, y), 0) - corner

    def disk(self, x, y, sx, sy):
        return np.hypot((self.u - x) / sx, (self.v - y) / sy)

    def bead(self, points, radius):
        height = np.zeros(self.shape, np.float32)
        for (x, y), (end_x, end_y) in zip(points, points[1:]):
            dx, dy = end_x - x, end_y - y
            near_x = (self.axis >= min(x, end_x) - radius) & (self.axis <= max(x, end_x) + radius)
            near_y = (self.axis >= min(y, end_y) - radius) & (self.axis <= max(y, end_y) + radius)
            local_u, local_v = self.u[:, near_x] - x, self.v[near_y, :] - y
            along = np.clip((local_u * dx + local_v * dy) / (dx * dx + dy * dy), 0, 1)
            distance = np.hypot(local_u - dx * along, local_v - dy * along)
            region = np.ix_(near_y, near_x)
            height[region] = np.maximum(height[region], np.sqrt(np.clip(1 - (distance / radius)**2, 0, 1)))
        return height

    def leaf(self, start, end, width):
        dx, dy = end[0] - start[0], end[1] - start[1]
        length = np.hypot(dx, dy)
        x, y = self.u - start[0], self.v - start[1]
        along = (x * dx + y * dy) / length**2
        cross = (x * dy - y * dx) / length
        contour = np.maximum(.001, width * np.sin(np.pi * np.clip(along, 0, 1))**.9)
        contour *= .96 + .04 * np.cos(31 * np.pi * along)
        body = np.clip(1 - abs(cross) / contour, 0, 1) ** .62
        body *= smooth(0, .13, along) * (1 - smooth(.83, 1, along))
        vein = np.exp(-(cross / .00155)**2) * body
        ribs = .5 + .5 * np.cos(2 * np.pi * (along * 7.5 - abs(cross) * 26))
        return .82 * body + .13 * vein + .065 * body * ribs

    def text(self, font, body, center, max_width, height):
        curve = bpy.data.curves.new(body, "FONT")
        curve.body, curve.font = body, font
        curve.space_character = 1.08
        guide = bpy.data.objects.new(body, curve)
        bpy.context.scene.collection.objects.link(guide)
        evaluated = guide.evaluated_get(bpy.context.evaluated_depsgraph_get())
        mesh = evaluated.to_mesh()
        mesh.calc_loop_triangles()
        points = np.array([(p.co.x, p.co.y) for p in mesh.vertices], dtype=np.float32)
        low = points.min(axis=0)
        extent = points.max(axis=0) - low
        width = min(max_width, extent[0] / extent[1] * height * 1.4)
        points = (points - low) / extent * (width, height) + (center[0] - .5 * width, center[1] - .5 * height)
        mask = np.zeros(self.shape, np.float32)
        for tri in mesh.loop_triangles:
            coords = points[np.asarray(tri.vertices)]
            low, high = coords.min(axis=0), coords.max(axis=0)
            x0, y0 = self.axis.searchsorted(low)
            x1, y1 = self.axis.searchsorted(high, side="right")
            u, v = self.u[:, x0:x1], self.v[y0:y1, :]
            signed = [(bx - ax) * (v - ay) - (by - ay) * (u - ax)
                      for (ax, ay), (bx, by) in zip(coords, np.roll(coords, -1, axis=0))]
            covered = np.logical_and.reduce([s >= 0 for s in signed]) | np.logical_and.reduce([s <= 0 for s in signed])
            np.maximum(mask[y0:y1, x0:x1], covered, out=mask[y0:y1, x0:x1])
        evaluated.to_mesh_clear()
        bpy.data.objects.remove(guide, do_unlink=True)
        bpy.data.curves.remove(curve)
        return blur(mask, 7)


def design(size=1024):
    drawing = Drawing(size)
    u, v = drawing.u, drawing.v
    rng = np.random.default_rng(1928)
    grain = tile_noise(size, 215, 277, rng)
    tooling = tile_noise(size, 53, 79, rng)

    outer = drawing.rectangle((.5, .5), (.498, .498), .042) + tooling * .0018
    bezel = drawing.rectangle((.5, .5), (.414, .436), .035)
    bronze = 1 - smooth(.006, .009, bezel)
    frame = (.058 * (1 - smooth(-.034, .002, outer)) +
             .011 * np.exp(-((outer + .036) / .008)**2) +
             .014 * np.exp(-((bezel - .015) / .011)**2))
    frame += tooling * .0018 + grain * .00042
    rim = .012 * np.exp(-((bezel + .002) / .006)**2)
    rim += .007 * np.exp(-((bezel + .018) / .0027)**2)
    depth = frame * (1 - bronze) + bronze * (.042 + rim + .00055 * tooling + .00016 * grain)

    # A stepped ridge over a rising sun, with a winding creek crossing three elevations.
    inset = (1 - smooth(.274, .279, abs(u - .5))) * smooth(.268, .279, v) * (1 - smooth(.734, .739, v))
    sx, sy = u - .52, (v - .607) * 1.29
    sun_radius = np.hypot(sx, sy)
    sun = (1 - smooth(.095, .103, sun_radius)) * smooth(.569, .575, v)
    rays = ((.5 + .5 * np.cos(25 * np.arctan2(sy, sx)))**12 * smooth(.107, .116, sun_radius) *
            (1 - smooth(.19, .208, sun_radius)) * smooth(.602, .625, v))
    depth += inset * (.007 * sun + .0034 * rays)
    crest = np.interp(drawing.axis, [.21, .275, .34, .383, .42, .475, .515, .565, .621, .685, .785],
                      [.505, .547, .549, .613, .585, .668, .614, .578, .619, .545, .507]).astype(np.float32)
    near_crest = np.interp(drawing.axis, [.21, .295, .355, .403, .48, .543, .6, .656, .71, .785],
                           [.484, .497, .566, .52, .494, .513, .549, .49, .536, .498]).astype(np.float32)
    far_face = (1 - smooth(crest - .002, crest + .004, v)) * smooth(.42, .49, v)
    near_face = (1 - smooth(near_crest - .003, near_crest + .004, v)) * smooth(.415, .471, v)
    ridges = (1 - smooth(.002, .007, abs(v - crest))) + .65 * (1 - smooth(.001, .005, abs(v - near_crest)))
    depth += inset * (.013 * far_face + .014 * near_face + .004 * ridges + .003 * near_face * tooling)
    facets = np.zeros(drawing.shape, np.float32)
    for points in [[(.384, .612), (.361, .561), (.308, .525)], [(.475, .666), (.466, .603), (.445, .559)],
                   [(.475, .664), (.505, .608), (.526, .574)], [(.622, .616), (.607, .581), (.561, .548)],
                   [(.354, .565), (.374, .52), (.408, .488)], [(.601, .549), (.565, .52), (.547, .483)],
                   [(.707, .532), (.678, .491), (.634, .467)]]:
        facets = np.maximum(facets, drawing.bead(points, .0044))
    depth += inset * .0056 * facets
    river = np.interp(drawing.axis, [.269, .3, .342, .382, .423, .454, .486, .50],
                      [.46, .365, .426, .566, .591, .534, .508, .51]).astype(np.float32)[:, None]
    river = blur(river, 22)
    width = .015 + .075 * (1 - smooth(.269, .49, v))
    river_u = (u - river) / width
    banks = (1 - smooth(.05, .21, abs(abs(river_u) - 1))) * smooth(.273, .285, v) * (1 - smooth(.463, .491, v))
    channel = (1 - smooth(.76, 1.06, abs(river_u))) * smooth(.273, .285, v) * (1 - smooth(.47, .49, v))
    ripples = (.5 + .5 * np.cos(v * 705 + river_u * .64 + .28 * tooling))**9 * channel
    depth += inset * (.006 * banks - .007 * channel + .0016 * ripples)

    branch, leaves = np.zeros(drawing.shape, np.float32), np.zeros(drawing.shape, np.float32)
    for mirror, lift in ((False, -.013), (True, .02)):
        def side(point):
            return (1 - point[0] if mirror else point[0], point[1] + lift)

        stem = [(.119, .232), (.161, .304), (.19, .398), (.19, .539), (.172, .626), (.141, .693), (.131, .738)]
        branch = np.maximum(branch, drawing.bead([side(p) for p in stem], .0056))
        fronds = [((.16, .305), (.117, .399), .018), ((.18, .348), (.246, .43), .025),
                  ((.19, .42), (.122, .51), .020), ((.19, .473), (.266, .555), .025),
                  ((.189, .539), (.117, .606), .018), ((.18, .59), (.232, .687), .022),
                  ((.161, .653), (.117, .714), .013), ((.145, .693), (.181, .763), .014)]
        for start, end, leaf_width in fronds:
            leaves = np.maximum(leaves, drawing.leaf(side(start), side(end), leaf_width))
    depth += .010 * branch + .015 * leaves

    fonts = Path(__file__).resolve().parent / "Fonts"
    font = bpy.data.fonts.load(str(fonts / "BebasNeue-Regular.ttf"))
    cast_type = np.maximum.reduce([drawing.text(font, body, (.5, center), width, height)
                                   for body, center, width, height in (("ORPHEUM", .868, .68, .061),
                                                                       ("ALDER CREEK", .784, .46, .032),
                                                                       ("MOTION PICTURES", .196, .61, .040),
                                                                       ("EST. MCMXXVIII", .126, .46, .027))])
    depth += .0059 * cast_type
    bands = np.maximum.reduce([drawing.bead([(left, z), (right, z)], radius)
                               for left, right, z, radius in ((.213, .787, .817, .0025), (.267, .733, .75, .0026),
                                                              (.228, .772, .247, .0028), (.289, .711, .158, .0018),
                                                              (.29, .71, .094, .0026))])
    depth += .0034 * bands
    bolts = np.zeros(drawing.shape, np.float32)
    for x, y in ((.142, .123), (.858, .123), (.142, .879), (.858, .879)):
        radius = drawing.disk(x, y, .021, .017)
        dome = np.sqrt(np.clip(1 - radius**2, 0, 1))
        slot = (1 - smooth(.001, .003, abs(v - y + .28 * (u - x)))) * (1 - smooth(.013, .016, abs(u - x)))
        bolts = np.maximum(bolts, np.maximum(dome - .5 * slot, 0))
    depth += .0106 * bolts
    polished = np.maximum.reduce((.57 * sun, .62 * rays, .64 * ridges, .53 * facets, .46 * ripples,
                                  .62 * banks, .82 * branch, .91 * leaves, cast_type, bands, bolts,
                                  np.clip(rim * 60, 0, 1)))
    deposits = np.clip(.63 + .43 * tooling - .77 * polished, 0, 1) * bronze
    if size > 1024:
        # The archive sculpt resolves casting peen, edge damage and individual stone pits.
        peen = tile_noise(size, 505, 697, rng)
        pores = tile_noise(size, 731, 905, rng)
        spalls = smooth(.37, .88, pores + .275 * peen)
        depth += bronze * (.00019 * peen - .00042 * spalls * deposits)
        depth += (1 - bronze) * (.00029 * peen - .00074 * spalls)
    return depth, bronze, polished, deposits
