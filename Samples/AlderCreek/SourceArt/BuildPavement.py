"""Author true relief and matching virtual maps for paving and facing brick."""

import argparse
from pathlib import Path
import sys

import bpy
import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / "Districts")]
from StreetSurfaces import cracks
from TownMaterials import Palette, png, tile_noise
from TownGeometry import camera
from DistrictGeometry import collection

SEEDS = {"Macadam": 7381, "ChipSeal": 3713, "RoadMend": 5232, "Terrazzo": 553, "BroomFinish": 931}
SEEDS["SierraFired"] = 7149


def masonry(size):
    """A running bond with recessed lime mortar, kiln darkening, broken arrises and pits."""
    rng = np.random.default_rng(SEEDS["SierraFired"])
    axis = np.arange(size, dtype=np.float32) / size
    u, v = axis[None, :], axis[:, None]
    noise = lambda k: tile_noise(size, k, k, rng)
    cloud, clay, coarse, grit = noise(6), noise(72), noise(219), noise(623)
    row = 24 * v + 0.024 * clay + 0.029 * coarse
    course = np.floor(row).astype(np.int32)
    col = 12 * u + (course % 2) * 0.5 + 0.009 * clay + 0.012 * coarse
    joint = np.minimum((0.5 - np.abs(col % 1 - 0.5)) * 0.21, (0.5 - np.abs(row % 1 - 0.5)) * 0.082)
    damage = np.clip((grit + 0.44 * coarse - 0.58) * 3, 0, 1)
    bevel = np.clip((joint - 0.003 - damage * 0.0013) / 0.006, 0, 1)
    bevel = bevel * bevel * (3 - 2 * bevel)
    kiln = rng.uniform(-1, 1, (24, 12)).astype(np.float32)[course % 24, np.floor(col).astype(np.int32) % 12]
    face = 0.00037 * clay + 0.00031 * coarse + 0.00019 * grit + 0.00052 * kiln - 0.0007 * damage
    z = bevel * (0.005 + face) + 0.00016 * grit
    color = (
        np.array([0.529, 0.239, 0.147], np.float32)
        + (0.068 * cloud + 0.082 * kiln + 0.049 * clay + 0.058 * grit - 0.09 * damage)[..., None]
    )
    mortar = np.array([0.535, 0.489, 0.409], np.float32) + (0.058 * clay + 0.061 * grit)[..., None]
    color = mortar + (color - mortar) * np.clip((joint - 0.003) * 480, 0, 1)[..., None]
    dx, dy = [(np.roll(z, 1, k) - np.roll(z, -1, k)) * (0.18 * size / period) for k, period in ((1, 2.5), (0, 2))]
    normal = np.stack((dx, dy, np.ones_like(dx)), axis=-1)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    orm = np.stack((0.69 + 0.31 * bevel, 0.835 - 0.07 * kiln + 0.049 * grit, np.zeros_like(z)), axis=-1)
    return z, (color, normal * 0.5 + 0.5, orm)


def relief(name, walk, size):
    seed = SEEDS[name]
    rng = np.random.default_rng(seed)
    unit = np.arange(size, dtype=np.float32) / size
    u, v = unit[None, :], unit[:, None]
    noise = lambda k: tile_noise(size, k, k, rng)
    broad, medium, flakes = noise(11), noise(52), noise(359)
    grain = rng.standard_normal((size, size), dtype=np.float32)
    grit = noise(713)
    edges = np.minimum(np.minimum(u, 1 - u), np.minimum(v, 1 - v))
    weight = np.clip(edges * 51, 0, 1)
    weight *= weight * (3 - 2 * weight)
    # Mineral inclusions and porous binder at three scales. Carve and darken the
    # same paths so the markings remain registered at every resident mip.
    aggregate = np.clip((flakes + 0.36 * grit + 0.27 * medium - 0.41) * 3.8, 0, 1)
    pore = np.clip((-0.50 - 0.56 * grit - 0.73 * flakes - 0.22 * grain) * 4.2, 0, 1)
    flaw = cracks(size, seed + 47)
    if name in ("ChipSeal", "BroomFinish"):
        flaw *= 0.20
    wear = np.clip(flaw + 0.26 * np.roll(flaw, 2, axis=1) + 0.21 * np.roll(flaw, -2, axis=0), 0, 1)
    if walk:
        groove = noise(66) * 0.03 + tile_noise(size, 9, 786, rng) * 0.10
        border = np.clip((0.0075 - edges + flakes * 0.0019) * 152, 0, 1)
        chip = np.clip((0.014 - edges + medium * 0.012) * 92, 0, 1) * pore
        height = (
            (
                0.055 * grain
                + 0.093 * flakes
                + 0.075 * grit
                + 0.193 * aggregate
                - 0.52 * pore
                + 0.24 * broad
                - 1.34 * wear
                + groove
            )
            * weight
            - 1.81 * border
            - 0.86 * chip
        )
        luminance = 0.656 + 0.084 * broad + 0.031 * medium + 0.053 * flakes + 0.023 * grain
        luminance += 0.052 * aggregate - 0.091 * pore - 0.181 * wear - 0.16 * border + groove * 0.28
        color = luminance[..., None] * np.array([1.035, 0.991, 0.917], np.float32)
        rough = 0.784 + 0.081 * broad + 0.046 * grit - 0.19 * aggregate
    else:
        patch = np.zeros_like(aggregate)
        if name == "RoadMend":
            seam = (
                np.maximum(np.abs((u - 0.684) / 0.179), np.abs((v - 0.492) / 0.304))
                + medium * 0.027
                + flakes * 0.019
            )
            patch = np.clip((1 - seam) * 20, 0, 1)
            wear = np.maximum(wear, np.clip(1 - np.abs(seam - 1) * 58, 0, 1))
        height = (
            0.056 * grain
            + 0.19 * flakes
            + 0.087 * grit
            + 0.309 * aggregate
            - 0.41 * pore
            + 0.28 * broad
            + 0.23 * medium
            - 1.87 * wear
            + 0.27 * patch
        ) * weight
        luminance = (
            0.295
            + 0.051 * broad
            + 0.031 * medium
            + 0.048 * flakes
            + 0.026 * grain
            + 0.091 * aggregate
            - 0.067 * pore
            - 0.144 * wear
            - 0.031 * patch
        )
        color = luminance[..., None] * np.array([0.957, 0.983, 1.01], np.float32)
        color += (aggregate * medium)[..., None] * np.array([0.056, 0.012, -0.032], np.float32)
        rough = 0.78 + 0.076 * broad + 0.071 * grit - 0.115 * aggregate - 0.083 * patch - 0.165 * wear
    height = np.clip(height, -2.93, 1.22).astype(np.float32)
    # Height in mm. Limit sub-pixel normal energy at grazing angles.
    dx = (np.roll(height, 1, 1) - np.roll(height, -1, 1)) * (size * 0.00034 / (1.15 if walk else 2.5))
    dy = (np.roll(height, 1, 0) - np.roll(height, -1, 0)) * (size * 0.00034 / 2.0)
    normals = np.stack((dx, dy, np.ones_like(dx)), axis=-1)
    normals /= np.linalg.norm(normals, axis=-1, keepdims=True)
    orm = np.stack((0.981 + 0.14 * height, rough, np.zeros_like(height)), axis=-1)
    return height * 0.001, (color, normals * 0.5 + 0.5, orm)


def maps(palette, name, images):
    mat = palette.plain(name + " | mineral composite", (1, 1, 1), 1, 1)
    graph = mat.node_tree
    pbr = graph.nodes.get("Principled BSDF")
    tex = []
    for i, (image, suffix) in enumerate(zip(images, ("base", "normals", "orm"))):
        path = palette.cache / f"{name}-{suffix}.png"
        png(path, np.rint(np.clip(image, 0, 1) * 255).astype(np.uint8))
        bitmap = bpy.data.images.load(str(path))
        bitmap.colorspace_settings.name = "sRGB" if not i else "Non-Color"
        bitmap["antId"] = "alder.surface." + path.stem
        bitmap["antVirtualTexture"] = True
        bitmap.pack()
        node = graph.nodes.new("ShaderNodeTexImage")
        node.image = bitmap
        node.location = (-670, 320 - i * 326)
        tex.append(node.outputs["Color"])
    graph.links.new(tex[0], pbr.inputs["Base Color"])
    normal = graph.nodes.new("ShaderNodeNormalMap")
    normal.location = (-310, -100)
    graph.links.new(tex[1], normal.inputs["Color"])
    graph.links.new(normal.outputs[0], pbr.inputs["Normal"])
    split = graph.nodes.new("ShaderNodeSeparateColor")
    split.location = (-325, -350)
    graph.links.new(tex[2], split.inputs[0])
    graph.links.new(split.outputs[1], pbr.inputs["Roughness"])
    graph.links.new(split.outputs[2], pbr.inputs["Metallic"])
    return mat


def build(args):
    name = args.asset
    walk = name in ("Terrazzo", "BroomFinish")
    width, height = (384 if walk else 768), 1024
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    scene = bpy.context.scene
    scene.name = name
    scene.unit_settings.system = "METRIC"
    root = collection(scene.collection, "Export")
    depth, images = masonry(2048) if name == "SierraFired" else relief(name, walk, 2048)
    mat = maps(Palette(args.cache), name, images)
    x, y = np.meshgrid(
        np.arange(width + 1, dtype=np.float32) / width, np.arange(height + 1, dtype=np.float32) / height
    )
    z = depth[np.rint(y * 2048).astype(np.int32) % 2048, np.rint(x * 2048).astype(np.int32) % 2048]
    if name != "SierraFired":
        z[:, (0, -1)] = z[(0, -1), :] = -0.0018 if walk else 0
    xyz = np.stack((x * (1.15 if walk else 2.5), y * 2, z), axis=-1).astype(np.float32)
    mesh = bpy.data.meshes.new(name)
    mesh.vertices.add(x.size)
    mesh.vertices.foreach_set("co", xyz.ravel())
    start = np.arange(x.size, dtype=np.int32).reshape(x.shape)[:-1, :-1]
    faces = np.stack((start, start + 1, start + width + 2, start, start + width + 2, start + width + 1), axis=-1)
    mesh.loops.add(faces.size)
    mesh.loops.foreach_set("vertex_index", faces.ravel())
    mesh.polygons.add(faces.size // 3)
    mesh.polygons.foreach_set("loop_start", np.arange(0, faces.size, 3, dtype=np.int32))
    mesh.polygons.foreach_set("use_smooth", np.ones(faces.size // 3, dtype=bool))
    mesh.update(calc_edges=True)
    uv = mesh.uv_layers.new(name="Mineral UV")
    uv.data.foreach_set("uv", np.stack((x, y), axis=-1).reshape(-1, 2)[faces.ravel()].ravel())
    mesh.materials.append(mat)
    obj = bpy.data.objects.new(name, mesh)
    obj["antId"] = "alder.pavement." + name.lower()
    obj["antVirtualGeometry"] = True
    root.objects.link(obj)
    scene.camera = camera(name + " inspection", (1.2, -0.56, 0.64), (0.55, 0.87, 0), 35)
    args.output.parent.mkdir(exist_ok=True, parents=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(args.output.resolve()), compress=True)
    print(name, "triangles", len(mesh.polygons), "height mm", float(z.min() * 1000), float(z.max() * 1000))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--asset", choices=SEEDS, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cache", type=Path, required=True)
    build(parser.parse_args(sys.argv[sys.argv.index("--") + 1 :]))
