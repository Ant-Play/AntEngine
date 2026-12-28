"""Build the editable Orpheum cast relief and its unique packed 4K PBR atlas in Blender."""

import argparse
import sys
from pathlib import Path

import bpy
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from OrpheumReliefDrawing import design, sample, smooth
from TownMaterials import Palette, png, tile_noise


WIDTH, HEIGHT = 1.11, 1.405
CENTER_X, CENTER_Z = -5.26, 1.455
FRONT_Y, BACK_Y = -.022, .005
ATLAS_GUTTER = .0234375
TEXTURE_SIZE = 4096
MESH_ID, MATERIAL_ID = "orpheum.relief.valley", "orpheum.relief.stone-and-cast-bronze"
MAP_NAMES = ("OrpheumRelief_BaseColor", "OrpheumRelief_Normal", "OrpheumRelief_ORM")


def make_maps(work, bronze_field, polished_field, deposit_field):
    """Bake patina, oxidized substrate, runoff, hammering and coarse limestone pores."""
    size = TEXTURE_SIZE
    rng = np.random.default_rng(1928)
    axis = np.linspace(0, 1, size, dtype=np.float32)
    interior = (axis - ATLAS_GUTTER) / (1 - 2 * ATLAS_GUTTER)
    bronze = sample(bronze_field, interior, interior)
    polished = sample(polished_field, interior, interior)
    deposits = sample(deposit_field, interior, interior)
    broad = tile_noise(size, 17, 12, rng)
    medium = tile_noise(size, 66, 88, rng)
    crystal = tile_noise(size, 340, 447, rng)
    fine = tile_noise(size, 984, 1261, rng)
    runoff = tile_noise(size, 177, 13, rng)
    u, v = axis[None, :], axis[:, None]
    wet_edge = .33 * (1 - smooth(.04, .40, v)) + .18 * (1 - smooth(.014, .1, np.minimum(u, 1 - u)))
    stone_pitting = smooth(.42, .84, crystal + .28 * fine)
    seams = np.exp(-((v - (.279 + .065 * u + .0072 * medium)) / .0052)**2)
    shale_grain = .38 * medium + .28 * fine + .34 * crystal
    limestone = .93 + .091 * broad + .049 * shale_grain - .1 * stone_pitting - .094 * seams - .31 * wet_edge
    hammer = .38 * medium + .42 * crystal + .20 * fine
    patina = smooth(.20, .84, deposits + .28 * broad + .25 * medium + .10 * runoff + wet_edge * .16)
    oxide = smooth(.49, .76, .46 + .22 * broad + .32 * medium + .095 * runoff) * (1 - patina)
    clean = (.30 + .70 * smooth(.05, .88, polished)) * (1 - .79 * patina - .38 * oxide)
    clean *= 1 + .092 * hammer
    ground = [.273, .19, .127]
    bronze_ridge = [.764, .546, .299]
    verdigris = [.249, .452, .372]
    oxide_rust = [.51, .287, .192]
    stone = [.762, .728, .643]
    paths = [work / (name + ".png") for name in MAP_NAMES]
    albedo = np.empty((size, size, 3), dtype=np.uint8)
    for index in range(3):
        metallic_color = (ground[index] + clean * (bronze_ridge[index] - ground[index]) +
                          .80 * patina * (verdigris[index] - ground[index]) +
                          .39 * oxide * (oxide_rust[index] - ground[index]))
        color = bronze * metallic_color + (1 - bronze) * stone[index] * limestone
        albedo[:, :, index] = np.rint(np.clip(color, 0, 1) * 255).astype(np.uint8)
    png(paths[0], albedo)
    del albedo

    # Macro relief is in the mesh. The normal texture adds independent microstructure in metres.
    bronze_micro = .00023 * hammer + .000097 * runoff + .000065 * fine - .00038 * patina
    limestone_micro = .00031 * fine + .00038 * crystal - .0004 * stone_pitting - .00021 * seams
    micro = bronze * bronze_micro + (1 - bronze) * limestone_micro
    step = (1 - 2 * ATLAS_GUTTER) * (size - 1)
    dy, dx = np.gradient(micro, HEIGHT / step, WIDTH / step)
    reciprocal = 1 / np.sqrt(dx * dx + dy * dy + 1)
    normal = np.empty((size, size, 3), dtype=np.uint8)
    for index, channel in enumerate((-dx * reciprocal, -dy * reciprocal, reciprocal)):
        normal[:, :, index] = np.rint((channel * .5 + .5) * 255).astype(np.uint8)
    png(paths[1], normal)
    del normal, dx, dy, reciprocal, micro, bronze_micro, limestone_micro

    orm = np.empty((size, size, 3), dtype=np.uint8)
    ao = (1 - .24 * patina - .081 * deposits) * bronze + (1 - bronze) * (1 - .24 * stone_pitting - .14 * seams)
    rough = bronze * (.58 - .23 * polished + .32 * patina + .07 * oxide + .052 * hammer)
    rough += (1 - bronze) * (.72 + .13 * stone_pitting + .061 * shale_grain + .06 * wet_edge)
    metal = bronze * np.clip(.87 + .12 * polished - .82 * patina - .51 * oxide, 0, 1)
    for index, channel in enumerate((ao, rough, metal)):
        orm[:, :, index] = np.rint(np.clip(channel, 0, 1) * 255).astype(np.uint8)
    png(paths[2], orm)
    return paths


def material(paths, work):
    mat = Palette(work).plain("Orpheum limestone and cast bronze", (1, 1, 1), 1, 1)
    mat["antId"] = MATERIAL_ID
    tree = mat.node_tree
    shader = tree.nodes.get("Principled BSDF")
    textures = []
    for index, path in enumerate(paths):
        image = bpy.data.images.load(str(path))
        image.name = path.stem
        image.colorspace_settings.name = "sRGB" if index == 0 else "Non-Color"
        image["antId"] = "orpheum.relief." + ("albedo", "normal", "orm")[index]
        image["antVirtualTexture"] = True
        image.pack()
        node = tree.nodes.new("ShaderNodeTexImage")
        node.label = ("Pigment and patina", "Hammered bronze and stone", "AO / Roughness / Metal")[index]
        node.location = (-780, 280 - index * 340)
        node.image = image
        textures.append(node)
    albedo, normal, orm = textures
    tree.links.new(albedo.outputs["Color"], shader.inputs["Base Color"])
    tangent = tree.nodes.new("ShaderNodeNormalMap")
    tangent.location = (-390, -35)
    tree.links.new(normal.outputs["Color"], tangent.inputs["Color"])
    tree.links.new(tangent.outputs["Normal"], shader.inputs["Normal"])
    channels = tree.nodes.new("ShaderNodeSeparateColor")
    channels.location = (-390, -280)
    tree.links.new(orm.outputs["Color"], channels.inputs["Color"])
    tree.links.new(channels.outputs["Green"], shader.inputs["Roughness"])
    tree.links.new(channels.outputs["Blue"], shader.inputs["Metallic"])
    occlusion = bpy.data.node_groups.new("glTF Material Output", "ShaderNodeTree")
    occlusion.interface.new_socket(name="Occlusion", in_out="INPUT", socket_type="NodeSocketFloat")
    output = tree.nodes.new("ShaderNodeGroup")
    output.node_tree = occlusion
    output.location = (5, -480)
    tree.links.new(channels.outputs["Red"], output.inputs["Occlusion"])
    return mat


def relief_mesh(collection, mat, depth, columns, rows):
    u = np.linspace(0, 1, columns, dtype=np.float32)
    v = np.linspace(0, 1, rows, dtype=np.float32)
    depth = sample(depth, u, v)
    z = CENTER_Z + (v - .5) * HEIGHT
    # The shoulders are clipped and rounded into the limestone jamb.
    shoulder = .052 * smooth(.44, .50, abs(v - .50))
    x = CENTER_X + WIDTH * (u - .5) * (1 - shoulder[:, None])
    y = FRONT_Y - depth
    front_coords = np.stack((x, y, np.broadcast_to(z[:, None], x.shape)), axis=-1).reshape((-1, 3))

    grid = np.arange(columns * rows, dtype=np.int32).reshape((rows, columns))
    quads = np.stack((grid[:-1, :-1], grid[:-1, 1:], grid[1:, 1:], grid[1:, :-1]), axis=-1).reshape((-1, 4))
    perimeter = np.concatenate((grid[0], grid[1:, -1], grid[-1, -2::-1], grid[-2:0:-1, 0]))
    second = np.roll(perimeter, -1)
    back = front_coords[perimeter].copy()
    back[:, 1] = BACK_Y
    back_index = columns * rows + np.arange(len(perimeter), dtype=np.int32)
    sides = np.stack((second, perimeter, back_index, np.roll(back_index, -1)), axis=-1)
    back_center = back_index[-1] + 1
    back_faces = np.stack((np.roll(back_index, -1), back_index, np.full_like(back_index, back_center)), axis=-1)
    coords = np.concatenate((front_coords, back, np.array([(CENTER_X, BACK_Y, CENTER_Z)], dtype=np.float32)))
    faces = np.concatenate((quads.reshape(-1), sides.reshape(-1), back_faces.reshape(-1)))
    starts = np.concatenate((4 * np.arange(len(quads) + len(sides), dtype=np.int32),
                             4 * (len(quads) + len(sides)) + 3 * np.arange(len(back_faces), dtype=np.int32)))

    mesh = bpy.data.meshes.new("Direct sculpt | landscape, cast type and limestone")
    mesh.vertices.add(len(coords))
    mesh.vertices.foreach_set("co", coords.reshape(-1))
    mesh.loops.add(len(faces))
    mesh.loops.foreach_set("vertex_index", faces)
    mesh.polygons.add(len(starts))
    mesh.polygons.foreach_set("loop_start", starts)
    shading = np.zeros(len(starts), dtype=np.bool_)
    shading[:len(quads)] = True
    mesh.polygons.foreach_set("use_smooth", shading)
    mesh.update(calc_edges=True)
    if mesh.validate(verbose=True):
        raise RuntimeError("Sculpt topology needed repair")

    uvs = np.stack(np.meshgrid(u, v), axis=-1).reshape((-1, 2))
    uvs = ATLAS_GUTTER + uvs * (1 - 2 * ATLAS_GUTTER)
    edge_uv = uvs[perimeter]
    back_uv = ATLAS_GUTTER / 3 + (edge_uv - ATLAS_GUTTER) / (1 - 2 * ATLAS_GUTTER) * (1 - 2 * ATLAS_GUTTER / 3)
    uvs = np.concatenate((uvs, back_uv, np.array([(.5, .5)], dtype=np.float32)))
    uv = mesh.uv_layers.new(name="Unique relief atlas", do_init=False)
    uv.uv.foreach_set("vector", uvs[faces].reshape(-1))
    mesh.materials.append(mat)
    obj = bpy.data.objects.new("Orpheum valley dedication relief", mesh)
    obj["antId"], obj["antVirtualGeometry"] = MESH_ID, True
    obj["Description"] = "Alder Creek's cinema dedication in carved limestone and cast bronze"
    collection.objects.link(obj)
    mesh.calc_loop_triangles()
    print(f"Orpheum dedication source: {len(mesh.vertices):,} vertices, {len(mesh.loop_triangles):,} triangles", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("--columns", default=664, type=int)
    parser.add_argument("--rows", default=842, type=int)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    if args.columns < 4 or args.rows < 4:
        parser.error("The relief requires at least four columns and four rows")
    args.work.mkdir(parents=True, exist_ok=True)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = "NONE"
    bpy.context.scene.unit_settings.system = "METRIC"
    collection = bpy.data.collections.new("Export")
    bpy.context.scene.collection.children.link(collection)
    detail_size = max(2048, args.columns, args.rows) if args.columns >= 1600 else 1024
    depth, bronze, polish, deposits = design(detail_size)
    paths = make_maps(args.work, bronze, polish, deposits)
    relief_mesh(collection, material(paths, args.work), depth, args.columns, args.rows)
    bpy.context.scene["Orpheum relief art direction"] = "1928 dedication: Deco sun, foothills, creek, and paired alder branches"
    bpy.ops.wm.save_as_mainfile(filepath=str(args.output.resolve()), compress=True)


if __name__ == "__main__":
    main()
