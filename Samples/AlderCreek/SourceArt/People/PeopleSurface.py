"""Author exportable Alder Creek fabric folds, skin detail and hair-card grain."""

import argparse
import sys
from pathlib import Path

import bpy
import numpy as np


DETAIL = {
    "Nora": {"seed": 31, "cloth": (.68, .89, 88, 124), "skin": (.33, .57, .38), "hair": .45},
    "June": {"seed": 28, "cloth": (.74, .84, 96, 108), "skin": (.31, .54, .36), "hair": .50},
    "Tess": {"seed": 36, "cloth": (.60, .82, 110, 104), "skin": (.34, .55, .37), "hair": .42},
}


def pixels(image):
    width, height = image.size
    data = np.empty(width * height * 4, dtype=np.float32)
    image.pixels.foreach_get(data)
    return data.reshape(height, width, 4)


def reduced(image, size):
    data = pixels(image)
    height, width = data.shape[:2]
    if height >= size and width >= size and height % size == width % size == 0:
        return data.reshape(size, height // size, size, width // size, 4).mean(axis=(1, 3))
    x = np.minimum((np.arange(size) + 0.5) * width / size, width - 1).astype(int)
    y = np.minimum((np.arange(size) + 0.5) * height / size, height - 1).astype(int)
    return data[y[:, None], x[None, :]]


def average3(field, radius):
    horizontal = (np.roll(field, radius, axis=1) + 2 * field + np.roll(field, -radius, axis=1)) * .25
    return (np.roll(horizontal, radius, axis=0) + 2 * horizontal + np.roll(horizontal, -radius, axis=0)) * .25


def slopes(height, target, limit):
    du = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * .5
    dv = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * .5
    direction = -np.stack((du, dv), axis=-1)
    magnitude = np.linalg.norm(direction, axis=-1)
    direction *= target / max(1e-6, float(np.percentile(magnitude, 90)))
    return np.clip(direction, -limit, limit)


def normal_encode(direction):
    width = np.ones((*direction.shape[:2], 1), dtype=np.float32)
    vectors = np.concatenate((direction, width), axis=-1)
    vectors /= np.linalg.norm(vectors, axis=-1, keepdims=True)
    return np.clip(vectors * .5 + .5, 0, 1)


def packed(work, resident, label, key, values):
    stable = f"alder-creek.people.{resident.lower()}.surface-{key}"
    image = next((item for item in bpy.data.images if item.get("antId") == stable), None)
    height, width = values.shape[:2]
    if image is None:
        image = bpy.data.images.new(f"{resident} {label}", width, height, alpha=False)
        image["antId"] = stable
    elif tuple(image.size) != (width, height):
        image.scale(width, height)
    image.colorspace_settings.name = "Non-Color"
    rgba = np.ones((*values.shape[:2], 4), dtype=np.float32)
    rgba[:, :, :3] = values
    image.pixels.foreach_set(rgba.reshape(-1))
    image.update()
    filename = f"{resident.lower()}-{key}.png"
    image.filepath_raw = str(work / filename)
    image.file_format = "PNG"
    image.save()
    image.pack()
    image.filepath_raw = "//textures/" + filename
    return image


def add_texture(material, image, role, row):
    nodes = material.node_tree.nodes
    node = nodes.get(role) or nodes.new("ShaderNodeTexImage")
    node.name = node.label = role
    node.image = image
    node.location = (-560, row)
    return node


def add_normal(material, image, strength):
    nodes = material.node_tree.nodes
    links = material.node_tree.links
    shader = nodes.get("Principled BSDF")
    texture = add_texture(material, image, "Export detail normal", -230)
    normal = nodes.get("Export tangent normal") or nodes.new("ShaderNodeNormalMap")
    normal.name = normal.label = "Export tangent normal"
    normal.location = (-280, -230)
    normal.space = "TANGENT"
    normal.inputs["Strength"].default_value = strength
    links.new(texture.outputs["Color"], normal.inputs["Color"])
    links.new(normal.outputs["Normal"], shader.inputs["Normal"])


def add_roughness(material, image):
    nodes = material.node_tree.nodes
    links = material.node_tree.links
    shader = nodes.get("Principled BSDF")
    texture = add_texture(material, image, "Export roughness", -500)
    channels = nodes.get("glTF roughness and metallic") or nodes.new("ShaderNodeSeparateColor")
    channels.name = channels.label = "glTF roughness and metallic"
    channels.location = (-280, -500)
    links.new(texture.outputs["Color"], channels.inputs["Color"])
    links.new(channels.outputs["Green"], shader.inputs["Roughness"])
    links.new(channels.outputs["Blue"], shader.inputs["Metallic"])


def roughness_rgb(roughness):
    return np.stack((np.ones_like(roughness), roughness, np.zeros_like(roughness)), axis=-1)


def find_material(collection, resident, key):
    stable = f"alder-creek.people.{resident.lower()}.material.{key}"
    return next(material for obj in collection.all_objects if obj.type == "MESH"
                for material in obj.data.materials if material and material.get("antId") == stable)


def author_detail(resident, collection, suit_normal, work):
    work.mkdir(parents=True, exist_ok=True)
    spec = DETAIL[resident]
    rng = np.random.default_rng(spec["seed"])
    cloth = find_material(collection, resident, "needle-woven-fabric")
    skin = find_material(collection, resident, "face-neck-and-hands")
    hair = find_material(collection, resident, "layered-hair-cards")

    # This is the exact CC0 cloth atlas used by the existing bodice/skirt/jacket UVs.
    source = bpy.data.images.load(str(suit_normal), check_existing=False)
    source.colorspace_settings.name = "Non-Color"
    cloth_size = 1024
    encoded = reduced(source, cloth_size)[:, :, :3]
    bpy.data.images.remove(source)
    strength, roughness, warp, weft = spec["cloth"]
    u, v = np.meshgrid(np.arange(cloth_size) / cloth_size, np.arange(cloth_size) / cloth_size)
    thread = np.sin(np.pi * 2 * warp * u) * (0.72 + 0.28 * np.cos(np.pi * 2 * weft * v))
    thread += .66 * np.sin(np.pi * 2 * weft * v + .43 * np.sin(2 * np.pi * warp * u))
    cloth_vectors = encoded * 2 - 1
    cloth_slopes = np.clip(cloth_vectors[:, :, :2] / np.maximum(.35, cloth_vectors[:, :, 2:3]), -.5, .5)
    cloth_slopes += slopes(thread, .075, .13)
    add_normal(cloth, packed(work, resident, "uniform tangent normals", "uniform-normal", normal_encode(cloth_slopes)), strength)
    # Roughness is a separate linear data map, never baked into the diffuse texture.
    yarn = average3(rng.normal(0, 1, (256, 256)).astype(np.float32), 3)
    weave_density = np.cos(2 * np.pi * 18 * u[::4, ::4]) * np.sin(2 * np.pi * 23 * v[::4, ::4])
    cloth_roughness = np.clip(roughness + .045 * yarn + .034 * weave_density, .69, .96)
    add_roughness(cloth, packed(work, resident, "uniform roughness", "uniform-roughness", roughness_rgb(cloth_roughness)))

    # Pores at two scales. The neutral pattern carries no diffuse pigment or baked light.
    small = rng.normal(0, 1, (512, 512)).astype(np.float32)
    fine = average3(small, 1)
    sparse_pores = np.maximum(-fine - .45, 0) ** 2
    relief = fine * .093 - sparse_pores * .39 + .11 * average3(average3(small, 5), 4)
    pore_strength, skin_roughness, skin_specular = spec["skin"]
    add_normal(skin, packed(work, resident, "skin tangent normals", "skin-normal",
                            normal_encode(slopes(relief, .088, .16))), pore_strength)
    mottling = average3(average3(small[::2, ::2], 4), 7)
    skin_map = np.clip(skin_roughness + .061 * mottling + .016 * fine[::2, ::2], .45, .68)
    add_roughness(skin, packed(work, resident, "skin roughness", "skin-roughness", roughness_rgb(skin_map)))
    skin.node_tree.nodes["Principled BSDF"].inputs["Specular IOR Level"].default_value = skin_specular

    # Track the existing card strand direction. Ignore absent coverage so cutout edges do
    # not turn into dark halos. The original MASK texture and cutoff are passed through.
    base = next(node.image for node in hair.node_tree.nodes if node.type == "TEX_IMAGE" and node.image and
                node.name not in {"Export detail normal", "Export roughness"})
    card = reduced(base, 512)
    coverage = np.clip((card[:, :, 3] - .28) * 3, 0, 1)
    luminance = card[:, :, :3] @ np.array([.2126, .7152, .0722], dtype=np.float32)
    across = average3(luminance * coverage, 4) / np.maximum(average3(coverage, 4), .05)
    strand = (average3(luminance, 1) - across) * coverage * average3(coverage, 2)
    add_normal(hair, packed(work, resident, "hair card tangent normals", "hair-normal",
                            normal_encode(slopes(strand, .22, .33))), spec["hair"])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--person", choices=DETAIL, required=True)
    parser.add_argument("--suit-normal", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--save", type=Path, required=True)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    if args.save.resolve() == Path(bpy.data.filepath).resolve():
        parser.error("choose a separate candidate .blend path")
    author_detail(args.person, bpy.data.collections["Export"], args.suit_normal, args.work)
    args.save.parent.mkdir(parents=True, exist_ok=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = "NONE"
    bpy.ops.wm.save_as_mainfile(filepath=str(args.save), compress=True)


if __name__ == "__main__":
    main()
