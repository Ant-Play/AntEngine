"""Metric, packed PBR surfaces shared by the shop, vehicles and street assets."""

from pathlib import Path
import sys, math, json
import bpy
import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent), str(HERE.parent / "Districts")]
from TownMaterials import png, tile_noise
from TownGeometry import Part as Part

SOURCES = json.loads((HERE / "Sources.json").read_bytes())["assets"]


def image_pixels(path):
    # Load all map types as stored, without applying a second sRGB transform.
    im = bpy.data.images.load(str(path), check_existing=False)
    im.colorspace_settings.name = "Non-Color"
    w, h = im.size
    if not w or not h:
        raise ValueError(path)
    data = np.empty(w * h * 4, np.float32)
    im.pixels.foreach_get(data)
    bpy.data.images.remove(im)
    return data.reshape(h, w, 4)[:, :, :3].copy()


def packed(im):
    return np.rint(np.clip(im, 0, 1) * 255).astype(np.uint8)


def norm(n, power):
    n = n * 2 - 1
    n[:, :, :2] *= power
    return 0.5 + 0.5 * n / np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 0.0001)


def box_filter(x, h):
    for a in (0, 1):
        x = (np.roll(x, -h, axis=a) + 2 * x + np.roll(x, h, axis=a)) * 0.25
    return x


class Surfaces:
    def __init__(self, folder, cache):
        self.raw = folder
        self.root = cache
        self.root.mkdir(exist_ok=True, parents=True)
        self.images = {}

    def source(self, key, res=1024):
        def load(layer):
            f = self.raw / SOURCES[key]["files"][layer]["file"]
            data = image_pixels(f)
            factor = data.shape[0] // res
            if data.shape[0] == res:
                return data
            if factor > 1 and data.shape[0] == res * factor:
                return data.reshape(res, factor, res, factor, 3).mean(axis=(1, 3))
            index = np.floor(np.arange(res) * data.shape[0] / res).astype(int)
            return data[index[:, None], index]

        return tuple(load(x) for x in ["Diffuse", "nor_gl", "arm"])

    def bake(self, key):
        paths = [self.root / (key + "-" + role + ".png") for role in ("color", "normal", "orm")]
        if all(p.is_file() for p in paths):
            return paths
        size = (
            2048
            if key in ("brick", "road", "walk")
            else (
                512
                if key
                in (
                    "polish",
                    "brushed",
                    "glaze",
                    "grain",
                    "rubber",
                    "fabric",
                    "sidewall",
                    "nickel",
                    "chrome",
                    "gloss",
                    "paint",
                    "coal",
                    "reflector",
                )
                else 1024
            )
        )
        name, ro, metal, power = {
            "brick": ("brick_wall_09", 0.76, 0, 0.98),
            "rustbrick": ("red_brick_03", 0.777, 0, 0.896),
            "mortared": ("brick_wall_09", 0.73, 0, 0.94),
            "timber": ("oak_wood_planks", 0.607, 0, 0.54),
            "bark": ("bark_platanus", 0.82, 0, 0.83),
            "plaster": ("rough_plaster_03", 0.748, 0, 0.58),
            "concrete": ("brushed_concrete", 0.85, 0, 0.727),
            "stone": ("concrete_floor_worn_001", 0.803, 0, 0.705),
            "road": ("asphalt_02", 0.743, 0, 0.77),
            "walk": ("concrete_floor_worn_001", 0.846, 0, 0.86),
            "leather": ("brown_leather", 0.568, 0.015, 0.63),
            "terrazzo": ("terrazzo_tiles", 0.461, 0.025, 0.37),
            "polish": ("concrete_floor_worn_001", 0.276, 0.024, 0.085),
            "brushed": ("concrete_floor_worn_001", 0.355, 0.89, 0.093),
            "glaze": ("concrete_floor_worn_001", 0.312, 0.045, 0.141),
            "grain": ("brown_leather", 0.605, 0.035, 0.52),
            "rubber": ("rough_plaster_03", 0.75, 0.012, 0.389),
            "fabric": ("rough_plaster_03", 0.765, 0, 0.266),
            "sidewall": ("concrete_floor_worn_001", 0.634, 0.011, 0.68),
            "nickel": ("concrete_floor_worn_001", 0.234, 0.901, 0.088),
            "chrome": ("concrete_floor_worn_001", 0.181, 0.976, 0.054),
            "paint": ("concrete_floor_worn_001", 0.295, 0.324, 0.091),
            "gloss": ("concrete_floor_worn_001", 0.31, 0.148, 0.07),
            "reflector": ("brushed_concrete", 0.25, 0.62, 0.103),
            "coal": ("concrete_floor_worn_001", 0.64, 0.02, 0.36),
            "traffic": ("brushed_concrete", 0.69, 0.021, 0.81),
        }[key]
        c, n, orm = self.source(name, size)
        n = norm(n, power)
        rng = np.random.default_rng(1328 + sum(map(ord, key)))
        slow = tile_noise(size, 6, 8, rng)
        grime = tile_noise(size, 28, 38, rng)
        grain = rng.normal(0, 1, (size, size)).astype(np.float32)
        uv = np.arange(size, dtype=np.float32) / size
        u, v = uv[None, :], uv[:, None]
        variance = orm[:, :, 1] - np.mean(orm[:, :, 1])
        rough = ro + variance * 0.81 + 0.04 * slow + 0.022 * grime
        occ = 0.81 + 0.19 * orm[:, :, 0]
        if key in ("brick", "rustbrick", "mortared"):
            c = c * np.array((0.921, 0.841, 0.767) if name == "brick_wall_09" else (1.27, 1.061, 0.92))
            # Mineral streaks follow the wall, not the mortar grid.
            run = tile_noise(size, 111, 4, rng)
            c *= np.clip(0.986 + slow * 0.07 + 0.087 * run + 0.033 * grime, 0.68, 1.18)[..., None]
        elif key in ("bark", "timber", "terrazzo", "road", "walk"):
            if key == "timber":
                c *= 0.956
            elif key == "bark":
                c *= 1.28
            elif key == "road":
                c = c * 0.737 + np.array((0.016, 0.025, 0.035))
                c *= np.clip(0.972 + grime * 0.073 + slow * 0.074, 0.72, 1.1)[..., None]
            elif key == "walk":
                color, normal, mask = self.source("brushed_concrete", size)
                c = 0.53 * c + 0.75 * color
                c *= np.clip(1 + 0.12 * slow + 0.068 * grime, 0.7, 1.16)[..., None]
                n = norm(0.54 * n + 0.46 * normal, 0.94)
        else:
            luma = c.mean(axis=2)
            # Preserve the tint of painted surfaces while replacing their uniform response.
            level = (luma - luma.mean()) / max(0.027, float(luma.std()))
            scale = (
                0.079
                if key in ("plaster", "leather", "grain", "fabric", "stone", "concrete", "rubber", "traffic")
                else 0.028
            )
            wear = np.clip(0.065 * level - 0.28 * slow - 0.22 * grime + 0.108 * grain - 0.33, 0, 1)
            c = np.stack([0.88 + scale * level + 0.023 * slow - 0.33 * wear] * 3, axis=-1)
            rough += wear * 0.52
            if key in ("brushed", "nickel", "chrome", "gloss", "polish", "paint", "glaze", "coal"):
                lines = tile_noise(size, 17, 498, rng)
                rough = ro + 0.06 * level + 0.021 * grain + 0.042 * grime + 0.036 * slow + 0.393 * wear
                if key in ("brushed", "nickel"):
                    rough += lines * 0.127
                    n[:, :, 1] += lines * 0.036
                for k in range(80):
                    x, y = rng.random(2)
                    ang = rng.random() * math.tau
                    rx, ry = (u - x + 0.5) % 1 - 0.5, (v - y + 0.5) % 1 - 0.5
                    scratch = np.maximum(0, 1 - np.abs(rx * math.sin(ang) + ry * math.cos(ang)) * size * 1.16)
                    scratch *= np.maximum(
                        0, 1 - np.abs(rx * math.cos(ang) - ry * math.sin(ang)) / rng.uniform(0.012, 0.123)
                    )
                    rough += scratch * 0.29
                    c *= 1 - scratch[..., None] * 0.088
                if key == "paint":
                    ripple = tile_noise(size, 188, 175, rng)
                    n[:, :, 0] += 0.012 * (np.roll(ripple, 1, axis=1) - ripple)
                    n[:, :, 1] += 0.012 * (np.roll(ripple, 1, axis=0) - ripple)
            if key == "fabric":
                thread = 0.5 * np.sin(u * math.tau * 211) + 0.5 * np.sin(v * math.tau * 182)
                c *= 1 + thread[..., None] * 0.086
                n[:, :, 1] += thread * 0.048
            if key == "traffic":
                chips = np.clip((0.65 * grain + 0.68 * grime + 0.38 * slow - 0.86) * 2.8, 0, 1)
                c *= 1 - 0.71 * chips[..., None]
                rough = rough + 0.17 * chips
        orm = np.stack((occ, np.clip(rough, 0.099, 0.966), np.full_like(rough, metal)), axis=2)
        for path, d in zip(paths, (c, n, orm)):
            png(path, packed(d))
        return paths

    def texture(self, graph, path, slot, vt=False):
        if path not in self.images:
            image = bpy.data.images.load(str(path), check_existing=False)
            image.name = "silver." + path.stem
            image["antId"] = "silver.map." + path.stem
            image["antVirtualTexture"] = vt
            image.colorspace_settings.name = "sRGB" if slot == 0 else "Non-Color"
            image.pack()
            image.filepath_raw = "//SurfaceMaps/" + path.name
            self.images[path] = image
        image = self.images[path]
        if vt:
            image["antVirtualTexture"] = True
        node = graph.nodes.new("ShaderNodeTexImage")
        node.image = image
        node.location = (-820, 310 - slot * 320)
        return node

    def apply(self, mat, key, tint=(1, 1, 1), vt=False, files=None, mask=False):
        paths = self.bake(key) if files is None else files
        graph = mat.node_tree
        shader = graph.nodes.get("Principled BSDF")
        if not shader:
            raise ValueError(mat.name)
        for k in ["Base Color", "Roughness", "Metallic", "Normal"]:
            for link in list(shader.inputs[k].links):
                graph.links.remove(link)
        for k in ["Roughness", "Metallic"]:
            shader.inputs[k].default_value = 1.0
        color = self.texture(graph, paths[0], 0, vt)
        base = color.outputs[0]
        if tuple(tint) != (1, 1, 1):
            mx = graph.nodes.new("ShaderNodeMix")
            mx.data_type = "RGBA"
            mx.blend_type = "MULTIPLY"
            mx.inputs[0].default_value = 1.0
            mx.location = (-364, 332)
            sock = {k.identifier: k for k in mx.inputs}
            sock["B_Color"].default_value = (*tint, 1)
            graph.links.new(base, sock["A_Color"])
            base = next(o for o in mx.outputs if o.type == "RGBA")
        graph.links.new(base, shader.inputs["Base Color"])
        if mask:
            threshold = graph.nodes.new("ShaderNodeMath")
            threshold.operation = "GREATER_THAN"
            threshold.inputs[1].default_value = 0.46
            graph.links.new(color.outputs["Alpha"], threshold.inputs[0])
            graph.links.new(threshold.outputs[0], shader.inputs["Alpha"])
        n = self.texture(graph, paths[1], 1, vt)
        bump = graph.nodes.new("ShaderNodeNormalMap")
        bump.location = (-361, 10)
        graph.links.new(n.outputs[0], bump.inputs["Color"])
        graph.links.new(bump.outputs[0], shader.inputs["Normal"])
        orm = self.texture(graph, paths[2], 2, vt)
        split = graph.nodes.new("ShaderNodeSeparateColor")
        split.location = (-361, -300)
        graph.links.new(orm.outputs[0], split.inputs[0])
        graph.links.new(split.outputs[1], shader.inputs["Roughness"])
        graph.links.new(split.outputs[2], shader.inputs["Metallic"])
        return mat
