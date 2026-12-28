"""Tileable, meter-scaled surfaces used by the Alder Creek architectural sources."""

from pathlib import Path
import struct
import zlib

import bpy
import numpy as np


def png(path, pixels):
    height, width, channels = pixels.shape
    assert channels in (3, 4)

    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))
    raw = np.zeros((height, 1 + width * channels), dtype=np.uint8)
    raw[:, 1:] = np.flipud(pixels).reshape(height, width * channels)
    fmt = struct.pack(">IIBBBBB", width, height, 8, 6 if channels == 4 else 2, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", fmt) +
                     chunk(b"IDAT", zlib.compress(raw.tobytes(), 7)) + chunk(b"IEND", b""))


def tile_noise(size, cells_x, cells_y, rng):
    x = np.arange(size, dtype=np.float32) * (cells_x / size)
    y = np.arange(size, dtype=np.float32)[:, None] * (cells_y / size)
    ix, iy = x.astype(int), y.astype(int)
    fx, fy = x - ix, y - iy
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    field = rng.uniform(-1, 1, (cells_y, cells_x)).astype(np.float32)
    top = field[iy, ix] * (1 - fx) + field[iy, (ix + 1) % cells_x] * fx
    bottom = field[(iy + 1) % cells_y, ix] * (1 - fx) + field[(iy + 1) % cells_y, (ix + 1) % cells_x] * fx
    return (top * (1 - fy) + bottom * fy).astype(np.float32)


def surface_maps(kind, size, seed):
    rng = np.random.default_rng(seed)
    unit = np.arange(size, dtype=np.float32) / size
    u, v = np.meshgrid(unit, unit)
    grain = rng.normal(0, 1, (size, size)).astype(np.float32)
    broad = tile_noise(size, 9, 8, rng)
    fine = tile_noise(size, 81, 63, rng)
    alpha = np.ones_like(u)
    if kind == "brick":
        row = np.floor(v * 16).astype(int)
        col = np.floor(u * 8 + (row % 2) * .5).astype(int)
        bx = (u * 8 + (row % 2) * .5) % 1
        by = v * 16 % 1
        inset = np.minimum(np.minimum(bx, 1 - bx) * 2, np.minimum(by, 1 - by))
        edge = np.clip((inset - .048 + fine * .018) * 31, 0, 1)
        kiln = rng.uniform(-1, 1, (16, 8)).astype(np.float32)[row, col % 8]
        clay = np.array([.63, .31, .205]) + kiln[:, :, None] * [.09, .065, .045]
        mortar = np.array([.58, .555, .49])
        color = mortar + (clay - mortar) * edge[:, :, None]
        height = edge * .63 + fine * .1 + grain * .028
        roughness = .88 - edge * .15 + broad * .08
    elif kind == "ceramic":
        tx, ty = (u * 8) % 1, (v * 8) % 1
        edge = np.clip((np.minimum(np.minimum(tx, 1 - tx), np.minimum(ty, 1 - ty)) - .014) * 42, 0, 1)
        glaze = rng.uniform(-.025, .025, (8, 8))[np.floor(v * 8).astype(int), np.floor(u * 8).astype(int)]
        color = np.array([.37, .38, .32]) + edge[:, :, None] * ([.48, .423, .304] + glaze[:, :, None])
        height = edge * .58 + fine * .013
        roughness = .82 - edge * .52 + fine * .04
    elif kind == "vinyl":
        stipple = tile_noise(size, 220, 180, rng) + .22 * grain
        color = np.ones((size, size, 3), dtype=np.float32) * [.64, .135, .115]
        height = .12 * stipple + .10 * fine
        roughness = .385 + stipple * .08
    elif kind == "terrazzo":
        chips = tile_noise(size, 124, 118, rng)
        flecks = np.floor((chips + 1) * 3) / 3
        color = np.array([.73, .695, .605]) + flecks[:, :, None] * [.12, .125, .13]
        dark = chips > .64
        color[dark] -= [.42, .4, .34]
        height = chips * .065
        roughness = .32 + chips * .085
    elif kind == "meadow":
        # Tileable wet/dry gradients and several directions of fine grass. Composite
        # linear relief separately so color changes do not turn into raised seams.
        wet = tile_noise(size, 4, 5, rng) * .52 + broad * .32 + fine * .17
        stubble = tile_noise(size, 212, 245, rng)
        blades = np.zeros_like(u)
        for a, b in ((3, 1), (-2, 3), (1, 5), (4, -3)):
            line = np.sin((u * a * 61 + v * b * 61 + fine * .19) * (2 * np.pi))
            blades += np.maximum(0, line) ** 4 * np.maximum(tile_noise(size, 192, 203, rng), 0)
        dry = np.clip(.3 - wet * .88 - stubble * .21, 0, 1)
        color = np.array([.263, .369, .158]) + dry[..., None] * [.32, .129, .113]
        color += (blades * .26 + grain * .026 + stubble * .084)[..., None]
        height = .16 + blades * .17 + fine * .14 + grain * .019 + stubble * .145
        roughness = .85 + fine * .081 + stubble * .048
    elif kind == "ashlar":
        # Brushed slabs with saw cuts, aggregate, weather stains and exposed quartz.
        edge = np.minimum(np.abs((u * 2 + .5) % 1 - .5), np.abs((v * 2 + .5) % 1 - .5))
        seam = np.clip(1.35 - edge * 166 + .4 * fine, 0, 1)
        pebbles = tile_noise(size, 355, 343, rng)
        brush = tile_noise(size, 16, 481, rng)
        fleck = np.clip((pebbles - .37) * 4, 0, 1)
        dust = .022 * grain + .05 * brush - .16 * fleck - .24 * seam
        color = np.array([.689, .661, .593]) + dust[..., None]
        height = .28 + .02 * grain + brush * .063 - .33 * seam - .056 * fleck
        roughness = .805 + broad * .071 - fleck * .18
    elif kind == "wire":
        diagonal = lambda coord: np.abs((coord + .5) % 1 - .5)
        strand = np.minimum(diagonal((u + v) * 8), diagonal((u - v) * 8))
        alpha = np.clip((.057 - strand) * size / 8, 0, 1)
        color = np.ones((size, size, 3), dtype=np.float32) * [.27, .32, .31]
        height = np.clip(1 - strand / .06, 0, 1)
        roughness = .55 + fine * .16
    else:
        raise ValueError(kind)
    color = np.clip(color + (broad * .035 + fine * .022 + grain * .01)[:, :, None], 0, 1)
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 1.6
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 1.6
    normal = np.stack((-dx, -dy, np.ones_like(dx)), axis=2)
    normal /= np.sqrt(np.sum(normal * normal, axis=2))[:, :, None]
    orm = np.stack((np.clip(.84 + height * .21, .35, 1), np.clip(roughness, .05, 1),
                    np.full_like(u, .8 if kind == "wire" else 0)), axis=2)
    albedo = np.dstack((color, alpha)) if kind == "wire" else color
    return [np.rint(a * 255).astype(np.uint8) for a in (albedo, normal * .5 + .5, orm)]


class Palette:
    def __init__(self, cache):
        self.cache = Path(cache)
        self.cache.mkdir(parents=True, exist_ok=True)
        self.materials = {}

    def plain(self, name, color, rough=.6, metal=0., emission=None, double=False):
        if name in self.materials:
            return self.materials[name]
        mat = bpy.data.materials.new(name)
        mat.use_nodes = True
        mat.use_backface_culling = not double
        mat["antId"] = "alder.material." + name.replace(" ", ".").lower()
        shader = mat.node_tree.nodes.get("Principled BSDF")
        shader.inputs["Base Color"].default_value = (*color, 1)
        shader.inputs["Roughness"].default_value = rough
        shader.inputs["Metallic"].default_value = metal
        mat.diffuse_color = (*color, 1)
        if emission:
            shader.inputs["Emission Color"].default_value = (*emission, 1)
            shader.inputs["Emission Strength"].default_value = 1
        self.materials[name] = mat
        return mat

    def thin_glass(self):
        mat = self.plain("Pale green plate glass", (.59, .76, .71), .16, .035, double=True)
        mat["antThinGlass"] = True
        mat.node_tree.nodes.get("Principled BSDF").inputs["Alpha"].default_value = .16
        mat.diffuse_color = (.59, .76, .71, .16)
        return mat

    def print_ink(self, name):
        mat = self.plain(name, (1, 1, 1), .79)
        path = Path(__file__).parent / "Artwork" / (name + ".png")
        image = bpy.data.images.load(str(path), check_existing=True)
        image["antId"] = "alder.illustration." + name
        image.colorspace_settings.name = "sRGB"
        image.pack()
        tree = mat.node_tree
        node = tree.nodes.new("ShaderNodeTexImage")
        node.image = image
        tree.links.new(node.outputs["Color"], tree.nodes.get("Principled BSDF").inputs["Base Color"])
        return mat

    def surface(self, name, kind, seed, size=1024, virtual=False):
        if name in self.materials:
            return self.materials[name]
        mask = kind == "wire"
        mat = self.plain(name, (1, 1, 1), 1, 1, double=mask)
        tree = mat.node_tree
        shader = tree.nodes.get("Principled BSDF")
        paths = [self.cache / f"{kind}-{seed}-{size}-{suffix}.png" for suffix in ("Albedo", "Normal", "ORM")]
        if not all(path.exists() for path in paths):
            for path, pixels in zip(paths, surface_maps(kind, size, seed)):
                png(path, pixels)
        textures = []
        for index, path in enumerate(paths):
            image = bpy.data.images.load(str(path), check_existing=True)
            image.name = path.stem
            image.colorspace_settings.name = "sRGB" if index == 0 else "Non-Color"
            image["antId"] = "alder.image." + path.stem
            image["antVirtualTexture"] = virtual
            image.pack()
            node = tree.nodes.new("ShaderNodeTexImage")
            node.image = image
            node.location = (-760, 240 - index * 320)
            textures.append(node)
        albedo, normal, orm = textures
        tree.links.new(albedo.outputs["Color"], shader.inputs["Base Color"])
        nmap = tree.nodes.new("ShaderNodeNormalMap")
        nmap.location = (-360, -140)
        tree.links.new(normal.outputs["Color"], nmap.inputs["Color"])
        tree.links.new(nmap.outputs["Normal"], shader.inputs["Normal"])
        split = tree.nodes.new("ShaderNodeSeparateColor")
        split.location = (-360, -410)
        tree.links.new(orm.outputs["Color"], split.inputs["Color"])
        tree.links.new(split.outputs["Green"], shader.inputs["Roughness"])
        tree.links.new(split.outputs["Blue"], shader.inputs["Metallic"])
        if mask:
            cutoff = tree.nodes.new("ShaderNodeMath")
            cutoff.operation = "GREATER_THAN"
            cutoff.inputs[1].default_value = .45
            tree.links.new(albedo.outputs["Alpha"], cutoff.inputs[0])
            tree.links.new(cutoff.outputs[0], shader.inputs["Alpha"])
        return mat
