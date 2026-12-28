"""Near-field evergreens and grasses along the approaches to Main Street."""

import math
import random

import bpy
from mathutils import Vector
import numpy as np

from DistrictGeometry import alder_spray, bark_limb
from TownMaterials import png


def needles(palette):
    """Build a branch silhouette with several scales of growth, shared by all the near trees."""
    material = palette.plain("Sierra spruce bough", (1, 1, 1), 0.83, double=True)
    recipe = palette.cache / "spruce-needles-v1.png"
    if not recipe.exists():
        size = 512
        axis = np.linspace(0, 1, size, dtype=np.float32)
        rng = random.Random(9784)
        rgba = np.empty((size, size, 4), dtype=np.float32)
        rgba[:] = (0.205, 0.315, 0.17, 0)

        def stroke(x, y, dx, dy, width, tone):
            def interval(a, b):
                return slice(
                    max(0, int((min(a, b) - width) * size) - 1), min(size, int((max(a, b) + width) * size) + 2)
                )

            xs, ys = interval(x, x + dx), interval(y, y + dy)
            u = axis[None, xs] - x
            v = axis[ys, None] - y
            t = (u * dx + v * dy) / (dx * dx + dy * dy)
            lateral = np.abs(u * dy - v * dx) / math.hypot(dx, dy)
            weight = np.clip((width * (1 - t * 0.81) - lateral) * size + 0.5, 0, 1)
            weight *= (t >= 0) & (t < 1)
            view = rgba[ys, xs]
            view[:, :, :3] += weight[..., None] * (tone - view[:, :, :3])
            np.maximum(weight, view[..., 3], out=view[..., 3])

        stroke(0.5, 0, 0, 0.965, 0.014, (0.23, 0.175, 0.106))
        for k in range(16):
            for side in (-1, 1):
                y = 0.047 + k * 0.055 + rng.uniform(0, 0.026)
                dx = side * rng.uniform(0.315, 0.438) * (1 - 0.92 * y**1.8)
                dy = min(0.966 - y, rng.uniform(0.138, 0.261))
                stroke(0.5, y, dx, dy, 0.024, (0.127, 0.221, 0.149))
                for j in range(30):
                    t = (j + 1) / 31
                    a = math.atan2(dy, dx) + (-1 if j % 2 else 1) * rng.uniform(0.51, 1.16)
                    size_j = rng.uniform(0.055, 0.099) * (1 - 0.35 * t)
                    tint = np.array([0.28, 0.406, 0.227]) * rng.uniform(0.62, 1.06) * (0.69 + 0.39 * t)
                    stroke(0.5 + dx * t, y + dy * t, math.cos(a) * size_j, math.sin(a) * size_j, 0.014, tint)
        png(recipe, np.rint(rgba * 255).astype(np.uint8))
    image = bpy.data.images.load(str(recipe), check_existing=True)
    image["antId"] = "alder.map.spruce"
    image.pack()
    graph = material.node_tree
    shader = graph.nodes.get("Principled BSDF")
    tex = graph.nodes.new("ShaderNodeTexImage")
    tex.image = image
    cutoff = graph.nodes.new("ShaderNodeMath")
    cutoff.operation = "GREATER_THAN"
    cutoff.inputs[1].default_value = 0.39
    graph.links.new(tex.outputs["Alpha"], cutoff.inputs[0])
    graph.links.new(cutoff.outputs[0], shader.inputs["Alpha"])
    graph.links.new(tex.outputs["Color"], shader.inputs["Base Color"])
    return material


def spruce(part, pos, height, bark, spray, seed):
    rng = random.Random(seed)
    foot = Vector(pos)
    top = Vector((rng.uniform(-0.048, 0.048), rng.uniform(-0.038, 0.038), 0.98)) * height
    path = [foot - Vector((0, 0, 0.24)), foot + top * 0.12, foot + top * 0.65, foot + top]
    bark_limb(part, path, [height * r for r in (0.026, 0.017, 0.009, 0.0015)], bark, 8)
    width = height * rng.uniform(0.142, 0.206)
    lowest = rng.uniform(0.119, 0.323)
    # The treetops keep their density. Smaller trees have fewer overlapping whorls.
    levels = min(12, max(7, round(height * 1.23)))
    for level in range(levels):
        t = level / levels
        count = 8 if t < 0.67 else 6
        phase = rng.random() * math.tau
        reach = width * (1 - 0.81 * t**1.27)
        for i in range(count):
            a = phase + (i + rng.uniform(-0.23, 0.23)) * math.tau / count
            root = foot + top * (lowest + (1 - lowest) * t + rng.uniform(-0.018, 0.018))
            up = rng.uniform(-0.36, 0.018) + 1.45 * t**3
            direction = Vector((math.cos(a), math.sin(a), up))
            span = reach * rng.uniform(0.74, 1.32)
            tilt = rng.uniform(-0.72, 0.73)
            alder_spray(part, root, direction, span, rng.uniform(0.81, 1.1), tilt, -0.146, spray)
            if (i + level) % 2:
                alder_spray(part, root, direction, span * 0.965, 0.67, tilt + 1.27, -0.105, spray)
    for i in range(3):
        alder_spray(
            part,
            foot + top * 0.902,
            Vector((math.cos(i), math.sin(i), 5)),
            height * 0.14,
            0.59,
            i * 1.11,
            0.055,
            spray,
        )


def tussock(part, x, y, ground, rng, shades):
    """Bent blades, with soil contact below the triangulated terrain."""
    h = rng.uniform(0.18, 0.61)
    for j in range(18):
        angle = rng.uniform(0, math.tau)
        d = Vector((math.cos(angle), math.sin(angle), 0))
        side = Vector((-d.y, d.x, 0)) * rng.uniform(0.012, 0.034)
        base = Vector((x, y, ground - 0.046)) + d * rng.uniform(0.0, 0.217)
        lift = h * rng.uniform(0.5, 1.12)
        mid = base + d * (lift * 0.23) + Vector((0, 0, lift * 0.66))
        tip = base + d * (lift * rng.uniform(0.34, 1.15)) + Vector((0, 0, lift))
        style = rng.choice(shades)
        part.panel([base - side, base + side, mid + side * 0.54, mid - side * 0.54], style)
        part.panel([mid - side * 0.54, mid + side * 0.54, tip], style)
