"""Parametric bodywork, trim, upholstery and machined surfaces, in metres."""

import math
import bpy
import numpy as np
from mathutils import Vector
from TownGeometry import Part
from TownMaterials import png, tile_noise


def samples(a, b, n):
    return [a + (b - a) * i / n for i in range(n + 1)]


def blend(a, b, t):
    return a + (b - a) * t


def ease(t):
    u = max(0, min(1, t))
    return u * u * (3 - 2 * u)


def bulge(t, width):
    return math.exp(-((t / width) ** 2))


def arc(n=64):
    return samples(0, 2 * math.pi, n)


def line(a, b, n=8):
    return [tuple(blend(x, y, t) for x, y in zip(a, b)) for t in samples(0, 1, n)]


class Shell(Part):
    def sheet(self, u, v, point, outside, material, scale=(1, 1)):
        """Join continuous rows with shared normals. Keep hard panel breaks separate."""
        a = len(self.vertices)
        m, n = len(u) - 1, len(v) - 1
        for t in v:
            self.vertices.extend(tuple(point(s, t)) for s in u)
        i = a + (n // 2) * (m + 1) + m // 2
        p = Vector(self.vertices[i])
        rev = (Vector(self.vertices[i + 1]) - p).cross(Vector(self.vertices[i + m + 1]) - p).dot(
            Vector(outside)
        ) < 0
        step = -1 if rev else 1
        for j in range(n):
            y0, y1 = scale[1] * j / n, scale[1] * (j + 1) / n
            for k in range(m):
                b = a + j * (m + 1) + k
                x0, x1 = scale[0] * k / m, scale[0] * (k + 1) / m
                ids = (b, b + 1, b + m + 2, b + m + 1)
                uv = ((x0, y0), (x1, y0), (x1, y1), (x0, y1))
                self.face(ids[::step], material, True, uv[::step])

    def roll(self, center, axis, profile, mat, count=72, caps=False):
        """Revolve a profile of (axial offset, radius) around a unit vector."""
        first = len(self.vertices)
        axis = Vector(axis).normalized()
        u = Vector((1, 0, 0)) if abs(axis.x) < 0.85 else Vector((0, 1, 0))
        u = (u - axis * u.dot(axis)).normalized()
        v = axis.cross(u)
        center = Vector(center)
        dirs = [u * math.cos(a) + v * math.sin(a) for a in arc(count)[:-1]]
        for height, r in profile:
            mid = center + axis * height
            self.vertices.extend(tuple(mid + d * r) for d in dirs)
        for j in range(len(profile) - 1):
            base = first + j * count
            for k in range(count):
                a, b = base + k, base + (k + 1) % count
                self.face(
                    (a, b, b + count, a + count),
                    mat,
                    True,
                    (
                        (k / count, j * 0.1),
                        ((k + 1) / count, j * 0.1),
                        ((k + 1) / count, (j + 1) * 0.1),
                        (k / count, (j + 1) * 0.1),
                    ),
                )
        if caps:
            self.face(reversed(range(first, first + count)), mat)
            end = first + count * (len(profile) - 1)
            self.face(range(end, end + count), mat)

    def oval(self, center, radii, mat, n=14, m=28):
        x, y, z = center
        a, b, c = radii
        self.sheet(
            arc(m),
            samples(-math.pi * 0.495, math.pi * 0.495, n),
            lambda s, t: (
                x + a * math.cos(s) * math.cos(t),
                y + b * math.sin(s) * math.cos(t),
                z + c * math.sin(t),
            ),
            (-1, 0, 0),
            mat,
        )

    def hose(self, pts, radius, mat, count=10):
        self.tube(pts, radius, mat, count)


def grain(mat, palette, key, roughness, power):
    graph = mat.node_tree
    if graph.nodes.get("Finish grain"):
        return
    shader = graph.nodes.get("Principled BSDF")
    path = palette.cache / ("coach-" + key + ".png")
    if not path.is_file():
        n = 1024
        rng = np.random.default_rng(436)
        t = tile_noise(n, 153, 139, rng)
        s = tile_noise(n, 15, 19, rng)
        f = rng.normal(0, 1, (n, n)).astype(np.float32)
        if key == "hide":
            t += 0.28 * np.sin(np.arange(n)[:, None] * 0.19635)
        r = roughness + power * (0.56 * t + 0.23 * s + 0.27 * f)
        png(
            path,
            np.rint(np.clip(np.stack((np.ones_like(r), r, np.zeros_like(r)), axis=-1), 0, 1) * 255).astype(
                np.uint8
            ),
        )
    image = bpy.data.images.load(str(path), check_existing=True)
    image["antId"] = "alder.map.coach." + key
    image.colorspace_settings.name = "Non-Color"
    if not image.packed_file:
        image.pack()
    tex = graph.nodes.new("ShaderNodeTexImage")
    tex.name = "Finish grain"
    tex.location = (-630, -155)
    tex.image = image
    split = graph.nodes.new("ShaderNodeSeparateColor")
    split.location = (-320, -100)
    graph.links.new(tex.outputs["Color"], split.inputs[0])
    graph.links.new(split.outputs[1], shader.inputs["Roughness"])
    shader.inputs["Roughness"].default_value = 1


class Finish:
    def __init__(self, palette, name, color):
        p = palette.plain
        self.body = p("Baked lacquer " + name, color, 0.222, 0.39)
        self.ivory = p("Pearl white hardtop", (0.829, 0.749, 0.551), 0.281, 0.196)
        self.rocker = p("Lower sill " + name, tuple(c * 0.32 for c in color), 0.333, 0.42)
        for mat in (self.body, self.ivory, self.rocker):
            node = mat.node_tree.nodes.get("Principled BSDF")
            node.inputs["Coat Weight"].default_value = 0.96
            node.inputs["Coat Roughness"].default_value = 0.106
            grain(mat, palette, "enamel", 0.247, 0.089)
        self.rubber = p("Vulcanized sidewalls", (0.018, 0.019, 0.022), 0.655)
        self.tread = p("Tread face", (0.026, 0.028, 0.032), 0.749)
        self.black = p("Flocked weather seal", (0.009, 0.009, 0.011), 0.607)
        self.gap = p("Recess graphite", (0.004, 0.005, 0.007), 0.796, 0, double=True)
        self.nickel = p("Vehicle nickel", (0.774, 0.795, 0.804), 0.159, 0.95)
        self.hub = p("Hub steel", (0.314, 0.361, 0.397), 0.249, 0.857)
        self.gold = p("Warmed brass script", (0.75, 0.426, 0.147), 0.223, 0.805)
        self.band = p("Porcelain whitewall compound", (0.769, 0.694, 0.533), 0.651)
        self.leather = p("Chestnut upholstery", (0.245, 0.063, 0.026), 0.565)
        self.piping = p("Wheat bolsters", (0.507, 0.223, 0.081), 0.497)
        self.felt = p("Cabin carpet", (0.036, 0.018, 0.012), 0.933)
        self.dash = p("Dashboard satin black", (0.022, 0.029, 0.029), 0.474)
        grain(self.leather, palette, "hide", 0.543, 0.179)
        self.glass = p("Curved laminated glazing", (0.095, 0.155, 0.152), 0.119, 0.03)
        self.glass["antThinGlass"] = True
        self.glass.node_tree.nodes.get("Principled BSDF").inputs["Alpha"].default_value = 0.268
        self.glass.diffuse_color = (0.095, 0.155, 0.152, 0.268)
        self.lens = p("Sealed beam lens", (0.65, 0.713, 0.716), 0.222, 0.65)
        self.flute = p("Lens prisms", (0.488, 0.561, 0.552), 0.32, 0.173)
        self.brake = p("Ruby brake lens", (0.449, 0.009, 0.004), 0.186, 0.207, (0.152, 0.003, 0.001))
        self.signal = p("Amber flasher lens", (0.864, 0.15, 0.008), 0.226, 0.17, (0.161, 0.024, 0.001))
        self.dial = p("Gauge lettering", (0.91, 0.788, 0.53), 0.5, 0.06, (0.19, 0.121, 0.044))
