"""Metric, tileable surfacing for Main Street. All authoring is done in Blender."""

import math
import random

import bpy
import numpy as np

from TownMaterials import png, tile_noise


def material(palette, name, kind, period, seed, tint=(1, 1, 1), size=1024, virtual=False):
    """Tint a shared aggregate map without duplicating a texture for each paver."""
    shader_material = palette.plain(name, tint, 1, 1)
    cache = palette.cache / f"{size}-{seed}-{period}"
    cache.mkdir(parents=True, exist_ok=True)
    paths = [cache / f"street-{kind}-v2-{suffix}.png" for suffix in ("color", "normal", "orm")]
    if not all(path.exists() for path in paths):
        for path, data in zip(paths, surface(kind, period, seed, size)):
            png(path, data)
    graph = shader_material.node_tree
    shader = graph.nodes.get("Principled BSDF")
    nodes = []
    for i, path in enumerate(paths):
        source = bpy.data.images.load(str(path), check_existing=True)
        source.name = path.stem
        source["antId"] = "alder.map." + path.stem
        source["antVirtualTexture"] = virtual
        source.colorspace_settings.name = "sRGB" if i == 0 else "Non-Color"
        if not source.packed_file:
            source.pack()
        tex = graph.nodes.new("ShaderNodeTexImage")
        tex.location = (-720, 320 - i * 330)
        tex.image = source
        nodes.append(tex)
    base = nodes[0].outputs["Color"]
    if tint != (1, 1, 1):
        multiply = graph.nodes.new("ShaderNodeMix")
        multiply.data_type = "RGBA"
        multiply.blend_type = "MULTIPLY"
        multiply.location = (-360, 400)
        multiply.inputs[0].default_value = 1
        # The glTF bridge recognizes the modern color Mix node as baseColorFactor.
        inputs = {socket.identifier: socket for socket in multiply.inputs}
        inputs["B_Color"].default_value = (*tint, 1)
        graph.links.new(base, inputs["A_Color"])
        base = next(socket for socket in multiply.outputs if socket.type == "RGBA")
    graph.links.new(base, shader.inputs["Base Color"])
    normal = graph.nodes.new("ShaderNodeNormalMap")
    normal.location = (-360, 0)
    graph.links.new(nodes[1].outputs["Color"], normal.inputs["Color"])
    graph.links.new(normal.outputs[0], shader.inputs["Normal"])
    split = graph.nodes.new("ShaderNodeSeparateColor")
    split.location = (-350, -330)
    graph.links.new(nodes[2].outputs["Color"], split.inputs[0])
    graph.links.new(split.outputs[1], shader.inputs["Roughness"])
    graph.links.new(split.outputs[2], shader.inputs["Metallic"])
    return shader_material


def cracks(size, seed):
    """Thin irregular branching fissures with worn shoulders, continuous across UV wraps."""
    rng = random.Random(seed)
    mask = np.zeros((size, size), np.float32)

    def split(x, y, angle, length, width, depth):
        heading = angle
        for step in range(length):
            heading += 0.17 * (angle - heading) + rng.uniform(-0.52, 0.52)
            if rng.random() < 0.04:
                angle = heading + rng.uniform(-0.52, 0.52)
            if depth and step > 8 and rng.random() < 0.012:
                split(x, y, heading + rng.choice((-1, 1)) * 0.94, rng.randint(20, 88), width * 0.52, depth - 1)
            weight = width * min(1, (length - step) / 16) * rng.uniform(0.62, 1.38)
            for i in range(4):
                x += 0.69 * math.cos(heading)
                y += 0.69 * math.sin(heading)
                for j in range(-2, 3):
                    a, b = int(y + j * math.cos(heading)) % size, int(x - j * math.sin(heading)) % size
                    mask[a, b] = max(mask[a, b], min(1.0, max(0, weight + 0.65 - abs(j))))

    for _ in range(11):
        split(
            rng.random() * size,
            rng.random() * size,
            rng.uniform(0, math.tau),
            rng.randint(42, 310),
            rng.uniform(0.38, 1.25),
            2,
        )
    return mask


def surface(kind, period, seed, size):
    rng = np.random.default_rng(seed)
    unit = np.arange(size, dtype=np.float32) / size
    u, v = unit[None, :], unit[:, None]
    broad = tile_noise(size, 7, 8, rng)
    grain = rng.standard_normal((size, size), dtype=np.float32)
    flecks = tile_noise(size, size // 3, size // 3, rng)
    medium = tile_noise(size, 49, 51, rng)
    stone = np.clip((flecks + grain * 0.34 - 0.5) * 3, 0, 1)
    pores = np.clip((-flecks - grain * 0.24 - 0.58) * 4, 0, 1)
    if kind == "asphalt":
        shoulder = np.maximum(0, 1 - np.minimum(v, 1 - v) * 11)
        path = v + 0.003 * np.sin(math.tau * u) + broad * 0.002
        tracks = sum(np.exp(-(((path - t) / 0.033) ** 2)) for t in (0.148, 0.363, 0.643, 0.862))
        patch = np.maximum(np.abs((u - 0.38) / 0.091), np.abs((v - 0.92) / 0.052))
        flaw = cracks(size, seed + 9)
        edge = tile_noise(size, 175, 92, rng) * 0.04
        tar = np.clip((1 - patch + edge) * 35, 0, 1)
        rim = np.clip(1 - abs(patch - edge - 1) * 22, 0, 1)
        level = (
            0.287
            + broad * 0.041
            + medium * 0.028
            + flecks * 0.046
            + grain * 0.028
            + stone * 0.048
            - pores * 0.025
            - flaw * 0.115
            - 0.041 * tracks
            - 0.054 * tar
            - 0.085 * rim
            - 0.08 * shoulder
        )
        gravel = np.clip((stone - 0.6) * 4, 0, 1) * shoulder
        color = level[..., None] * [0.98, 1.0, 1.012] + gravel[..., None] * [0.19, 0.147, 0.096]
        height = 0.025 * grain + 0.045 * flecks + 0.026 * medium - 0.23 * flaw - 0.12 * rim
        rough = 0.79 - 0.088 * tracks - 0.17 * rim - 0.15 * flaw + broad * 0.09 + grain * 0.05
    elif kind == "bark":
        strain = tile_noise(size, 9, 4, rng)
        stripe = u + strain * 0.036 + medium * 0.003
        veins = np.abs(np.sin(stripe * math.tau * 24.0 + 2.4 * broad))
        splits = np.maximum(0.0, 1 - veins * 5) * np.clip(0.6 + medium + strain, 0, 1)
        flakes = tile_noise(size, 156, 57, rng)
        color = (
            np.array([0.355, 0.302, 0.237])
            + (strain * 0.07 + broad * 0.08 + flakes * 0.075 + 0.027 * grain - 0.14 * splits)[..., None]
        )
        lichen = np.clip((medium * 0.35 + broad * 0.42 + flecks * 0.16 - 0.28) * 6, 0, 1)
        color += lichen[..., None] * [0.118, 0.147, 0.085]
        height = veins * 0.54 - 0.51 * splits + 0.10 * flakes + 0.032 * grain
        rough = 0.86 - 0.055 * flakes + 0.048 * grain
    elif kind == "timber":
        band = tile_noise(size, 9, 102, rng)
        veins = np.sin(math.tau * (v * 85 + broad * 0.29 + band * 0.13))
        color = (
            np.array([0.51, 0.333, 0.208])
            + (0.06 * broad + 0.064 * band + 0.023 * veins + 0.016 * grain)[..., None]
        )
        height = 0.036 * veins + 0.033 * grain + 0.15 * band
        rough = 0.66 - 0.12 * band + 0.032 * grain
    else:
        washed = tile_noise(size, 22, 29, rng)
        trowel = tile_noise(size, 9, 370, rng)
        worn = broad * 0.055 + medium * 0.034 + 0.026 * washed + 0.025 * flecks + 0.017 * grain
        if kind == "concrete":
            worn += 0.017 * trowel - 0.105 * cracks(size, seed + 9)
        color = np.array([0.708, 0.683, 0.620]) if kind == "concrete" else np.array([0.867, 0.858, 0.834])
        color = color + (worn - 0.09 * pores + 0.055 * stone)[..., None]
        height = 0.027 * grain + 0.08 * flecks + 0.023 * medium - 0.09 * pores + 0.015 * trowel
        rough = 0.82 + 0.095 * broad - 0.12 * stone + 0.032 * grain
    dx = (np.roll(height, 1, axis=1) - np.roll(height, -1, axis=1)) * (size / period) * 0.0011
    dy = (np.roll(height, 1, axis=0) - np.roll(height, -1, axis=0)) * (size / period) * 0.0011
    normals = np.stack((dx, dy, np.ones_like(dx)), axis=-1)
    normals /= np.linalg.norm(normals, axis=-1, keepdims=True)
    orm = np.stack((np.clip(0.985 + 0.22 * height, 0.45, 1), rough, np.zeros_like(rough)), axis=-1)
    for value in (color, normals * 0.5 + 0.5, orm):
        yield np.rint(np.clip(value, 0, 1) * 255).astype(np.uint8)
