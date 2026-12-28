"""Build the openwork cast-metal crest along the Orpheum marquee's front edge."""

import argparse
import math
from pathlib import Path
import sys

import bpy
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from OrpheumReliefDrawing import smooth
from TownMaterials import Palette, png, tile_noise


MESH_ID = "orpheum.marquee.openwork-crest"
MATERIAL_ID = "orpheum.marquee.cast-and-enamel"
ENAMEL_ID = "orpheum.marquee.vitreous-enamel-coat"
TEXTURE_SIZE = 2048


def atlas(work, strips):
    """Lay polished edges, worn green enamel and exposed bronze in individual UV strips."""
    size = TEXTURE_SIZE
    axis = np.linspace(0, 1, size, dtype=np.float32)
    u, v = axis[None, :], axis[:, None]
    rng = np.random.default_rng(4427)
    cast = tile_noise(size, 173, 92, rng)
    chips = tile_noise(size, 561, 410, rng)
    runoff = tile_noise(size, 88, 19, rng)
    broad = tile_noise(size, 22, 27, rng)
    phase = np.clip((v * strips) % 1, .11, .89)
    angle = (phase - .11) * (math.tau / .78)
    shoulder = abs(np.cos(angle))
    edge = smooth(.82, .995, shoulder + .07 * cast)
    ravel = smooth(.42, .77, .52 + .27 * runoff + .21 * broad + .16 * cast)
    enamel = (1 - edge) * (1 - .62 * ravel * smooth(.30, .73, chips))
    patina = smooth(.24, .76, .35 + .37 * broad + .19 * runoff - .56 * edge)
    gold = (.54 + .40 * edge) * (1 - .69 * patina) * (1 + .06 * cast)
    tarnish = [.208, .146, .088]
    bright = [.763, .601, .346]
    green = [.060, .224, .18]
    wash = [.160, .327, .267]
    colors = []
    for index in range(3):
        bronze_color = tarnish[index] + gold * (bright[index] - tarnish[index])
        glaze = green[index] + patina * (wash[index] - green[index]) + .026 * cast + .011 * chips
        colors.append((1 - .94 * enamel) * bronze_color + .94 * enamel * glaze)
    dented_height = .042 * chips + .073 * cast - .07 * ravel + .033 * np.sin(u * 2110 + .72 * cast)
    dy, dx = np.gradient(dented_height)
    dx *= 5.1
    dy *= 3.2
    norm = np.sqrt(1 + dx * dx + dy * dy)
    rough = .35 + .24 * patina + .11 * enamel + .07 * ravel + .039 * cast
    metal = (1 - enamel) * (.91 - .69 * patina) + .11 * enamel
    occlusion = 1 - .16 * ravel * (1 - edge) - .12 * patina
    paths = [work / (name + ".png") for name in ("OrpheumCrest_BaseColor", "OrpheumCrest_Normal", "OrpheumCrest_ORM")]
    for path, values in zip(paths, (colors, (.5 - dx / (2 * norm), .5 - dy / (2 * norm), .5 + .5 / norm),
                                     (occlusion, rough, metal))):
        pixels = np.rint(np.clip(np.stack(values, axis=-1), 0, 1) * 255).astype(np.uint8)
        png(path, pixels)
    return paths


def shaded_surface(work, paths):
    mat = Palette(work).plain("Orpheum cast brass and vitreous enamel", (1, 1, 1), 1, 1)
    mat["antId"] = MATERIAL_ID
    tree = mat.node_tree
    shader = tree.nodes.get("Principled BSDF")
    nodes = []
    for i, path in enumerate(paths):
        image = bpy.data.images.load(str(path))
        image.colorspace_settings.name = "sRGB" if i == 0 else "Non-Color"
        image["antId"] = "orpheum.crest." + ("albedo", "normal", "orm")[i]
        image["antVirtualTexture"] = True
        image.pack()
        tex = tree.nodes.new("ShaderNodeTexImage")
        tex.location = (-650, 250 - 330 * i)
        tex.image = image
        nodes.append(tex)
    tree.links.new(nodes[0].outputs["Color"], shader.inputs["Base Color"])
    bump = tree.nodes.new("ShaderNodeNormalMap")
    bump.location = (-340, -40)
    tree.links.new(nodes[1].outputs["Color"], bump.inputs["Color"])
    tree.links.new(bump.outputs["Normal"], shader.inputs["Normal"])
    split = tree.nodes.new("ShaderNodeSeparateColor")
    split.location = (-320, -350)
    tree.links.new(nodes[2].outputs["Color"], split.inputs["Color"])
    tree.links.new(split.outputs["Green"], shader.inputs["Roughness"])
    tree.links.new(split.outputs["Blue"], shader.inputs["Metallic"])
    group = bpy.data.node_groups.new("glTF Material Output", "ShaderNodeTree")
    group.interface.new_socket(name="Occlusion", in_out="INPUT", socket_type="NodeSocketFloat")
    output = tree.nodes.new("ShaderNodeGroup")
    output.node_tree = group
    output.location = (10, -430)
    tree.links.new(split.outputs["Red"], output.inputs["Occlusion"])
    return mat


def interpolate(keys, values, samples):
    """Interpolate authoring stations with continuous slopes along the casting."""
    keys, values = np.asarray(keys), np.asarray(values)
    slopes = np.gradient(values, keys)
    segment = np.clip(keys.searchsorted(samples, side="right") - 1, 0, len(keys) - 2)
    span = keys[segment + 1] - keys[segment]
    t = (samples - keys[segment]) / span
    return ((2 * t**3 - 3 * t**2 + 1) * values[segment] + (-2 * t**3 + 3 * t**2) * values[segment + 1] +
            (t**3 - 2 * t**2 + t) * span * slopes[segment] + (t**3 - t**2) * span * slopes[segment + 1])


def casting(centers, rise, depth, radial, strip, strips, closed=False, coat_enamel=False):
    count = len(centers)
    axial = np.linspace(0, 1, count, endpoint=not closed, dtype=np.float32)
    spin = np.arange(radial, dtype=np.float32) * math.tau / radial
    smooth_angle = lambda angle: np.sign(angle) * abs(angle)**.72
    tangent = np.roll(centers, -1, axis=0) - np.roll(centers, 1, axis=0) if closed else np.gradient(centers, axis=0)
    across = np.cross(tangent, (0, 1, 0))
    across /= np.linalg.norm(across, axis=1, keepdims=True)
    toward = np.cross(tangent, across)
    toward /= np.linalg.norm(toward, axis=1, keepdims=True)
    sine, cosine = np.sin(spin), np.cos(spin)
    # A narrow cast ridge rounds onto the back and the front of every wing or sash.
    chased = 1 + .079 * np.cos(spin * 4) + .013 * np.cos(spin * 8 + 6 * axial[:, None])
    peen = 1 + .006 * np.sin(63 * axial[:, None] + spin * 3 + strip * 1.12)
    positions = (centers[:, None, :] + .5 * across[:, None, :] * (rise * smooth_angle(cosine) * chased * peen)[:, :, None] +
                 .5 * toward[:, None, :] * (depth * smooth_angle(sine) * chased * peen)[:, :, None]).reshape((-1, 3))

    first = np.arange(count if closed else count - 1, dtype=np.int32)[:, None]
    last = (first + 1) % count
    side = np.arange(radial, dtype=np.int32)[None, :]
    after = (side + 1) % radial
    quads = np.stack((first * radial + side, first * radial + after, last * radial + after,
                      last * radial + side), axis=-1).reshape((-1, 4))
    u0 = first / (count if closed else count - 1) + np.zeros_like(side)
    u1 = (first + 1) / (count if closed else count - 1) + np.zeros_like(side)
    v0 = side / radial + np.zeros_like(first)
    v1 = (side + 1) / radial + np.zeros_like(first)
    uvs = np.stack((np.stack((u0, v0), axis=-1), np.stack((u0, v1), axis=-1),
                    np.stack((u1, v1), axis=-1), np.stack((u1, v0), axis=-1)), axis=-2).reshape((-1, 2))
    caps = np.empty((0, 3), dtype=np.int32)
    if not closed:
        front_center, back_center = len(positions), len(positions) + 1
        positions = np.concatenate((positions, centers[[0, -1]]))
        end = (count - 1) * radial
        side, after = side.ravel(), after.ravel()
        caps = np.concatenate((np.stack((after, side, np.full(radial, front_center)), axis=-1),
                               np.stack((end + side, end + after, np.full(radial, back_center)), axis=-1)))
        rim = np.stack((.5 + .43 * cosine, .5 + .43 * sine), axis=1)
        cap_center = np.full_like(rim, .5)
        cap_uv = np.concatenate((np.stack((rim[after], rim[side], cap_center), axis=1),
                                 np.stack((rim[side], rim[after], cap_center), axis=1)), axis=0).reshape((-1, 2))
        uvs = np.concatenate((uvs, cap_uv))
    uvs[:, 0] = .012 + uvs[:, 0] * .976
    uvs[:, 1] = (strip + .11 + .78 * uvs[:, 1]) / strips
    materials = np.zeros(len(quads) + len(caps), dtype=np.int32)
    if coat_enamel:
        # Coat the enamel web on either face. The rolled brass edges and cast end caps stay exposed.
        face_angle = (np.arange(radial) + .5) * math.tau / radial
        glazed = abs(np.cos(face_angle)) < .72
        materials[:len(quads)].reshape(-1, radial)[:] = glazed
    return positions, quads, caps, uvs, materials


WINGS = (
    ((2.78, 3.07, 3.43, 3.82, 4.23, 4.61), (4.425, 4.613, 4.777, 4.858, 4.779, 4.57), (.022, .093, .139, .157, .098, .030), .17),
    ((2.92, 3.24, 3.52, 3.87, 4.24, 4.54), (4.400, 4.501, 4.592, 4.663, 4.625, 4.49), (.018, .074, .095, .101, .074, .025), .151),
    ((3.15, 3.38, 3.63, 3.97, 4.25, 4.47), (4.385, 4.437, 4.481, 4.501, 4.484, 4.423), (.015, .043, .063, .069, .053, .026), .122),
)


def crest():
    pieces = []
    strips = 24
    for side in (-1, 1):
        for grade, (x, z, tall, thick) in enumerate(WINGS):
            t = np.linspace(0, 1, (420, 365, 308)[grade], dtype=np.float32)
            keys = (0, .167, .36, .59, .83, 1)
            span = interpolate(keys, x, t)
            mass = np.maximum(.012, interpolate(keys, tall, t))
            # Cleared center leaves the wall lettering in view. Both castings turn onto the canopy returns.
            front = -3.255 + .55 * np.maximum(span - 4.06, 0) + .038 * grade
            front += .02 * side * np.sin(math.pi * t) + .033 * smooth(.0, .25, 1 - t)
            height = interpolate(keys, z, t) + .013 * side * np.sin(t * 4.4 + grade) * (1 - t)
            centers = np.stack((side * span, front, height), axis=1)
            width = thick * (.68 + .44 * np.sin(math.pi * t)) * (1 - .72 * t**3)
            pieces.append(casting(centers, mass[:, None], width[:, None], 64, len(pieces), strips, coat_enamel=True))

    iris_x, iris_y, iris_z = -4.29, -3.28, 4.634
    for index, (radius, height, thickness) in enumerate(((.261, .047, .112), (.169, .032, .09), (.077, .022, .07))):
        theta = np.arange(471 - index * 50, dtype=np.float32) * math.tau / (471 - index * 50)
        # The outer octagonal bezel gives way to rounder concentric projector rings.
        shape = radius * (1 - (.042 if index == 0 else .016) * np.cos(theta * 8))
        centers = np.stack((iris_x + shape * np.cos(theta), iris_y - index * .022 + .016 * np.cos(2 * theta),
                            iris_z + shape * np.sin(theta)), axis=1)
        pieces.append(casting(centers, height * (1 + .085 * np.cos(8 * theta[:, None])),
                              thickness, 80, len(pieces), strips, closed=True))

    for finger in range(8):
        angle = math.tau * finger / 8
        t = np.linspace(0, 1, 93, dtype=np.float32)
        radius = .086 + .168 * t
        theta = angle + (.44 - .31 * t) * (1 - t)
        front = iris_y - .037 * np.sin(math.pi * t)
        shape = np.stack((iris_x + radius * np.cos(theta), front, iris_z + radius * np.sin(theta)), axis=1)
        width = (.014 + .020 * (.5 + .5 * np.cos(t * math.tau)))[:, None]
        pieces.append(casting(shape, width, .050, 36, len(pieces), strips))

    for side, anchor in ((-1, 3.12), (-1, 4.47), (1, 3.12), (1, 4.43)):
        t = np.linspace(0, 1, 63, dtype=np.float32)
        x = side * (anchor + .049 * np.sin(t * math.pi))
        y = -3.105 + .55 * max(anchor - 4.06, 0) - .070 * t
        centers = np.stack((x, y, 4.352 + .138 * t), axis=1)
        pieces.append(casting(centers, .075, .112, 36, len(pieces), strips))
    return pieces, strips


def mesh_from_castings(collection, material, enamel, pieces):
    vertices, indices, offsets, atlas_uv, surface_slots = [], [], [], [], []
    vertex_count, index_count = 0, 0
    for coords, quads, caps, uv, slots in pieces:
        vertices.append(coords)
        indices.extend((quads.reshape(-1) + vertex_count, caps.reshape(-1) + vertex_count))
        offsets.extend((index_count + 4 * np.arange(len(quads), dtype=np.int32),
                        index_count + quads.size + 3 * np.arange(len(caps), dtype=np.int32)))
        atlas_uv.append(uv)
        surface_slots.append(slots)
        vertex_count += len(coords)
        index_count += quads.size + caps.size
    vertices = np.concatenate(vertices).astype(np.float32)
    indices = np.concatenate(indices)
    offsets = np.concatenate(offsets)
    atlas_uv = np.concatenate(atlas_uv).astype(np.float32)
    mesh = bpy.data.meshes.new("Marquee | swept wings and open projector bezel")
    mesh.vertices.add(len(vertices))
    mesh.vertices.foreach_set("co", vertices.reshape(-1))
    mesh.loops.add(len(indices))
    mesh.loops.foreach_set("vertex_index", indices)
    mesh.polygons.add(len(offsets))
    mesh.polygons.foreach_set("loop_start", offsets)
    mesh.polygons.foreach_set("use_smooth", np.ones(len(offsets), dtype=np.bool_))
    mesh.update(calc_edges=True)
    if mesh.validate(verbose=True):
        raise RuntimeError("Cast topology needed repair")
    uv = mesh.uv_layers.new(name="Cast and enamel strips", do_init=False)
    uv.uv.foreach_set("vector", atlas_uv.reshape(-1))
    mesh.materials.append(material)
    mesh.materials.append(enamel)
    mesh.polygons.foreach_set("material_index", np.concatenate(surface_slots))
    obj = bpy.data.objects.new("Orpheum openwork marquee crest", mesh)
    obj["antId"], obj["antVirtualGeometry"] = MESH_ID, True
    collection.objects.link(obj)
    mesh.calc_loop_triangles()
    print(f"Orpheum marquee crest source: {len(mesh.vertices):,} vertices, {len(mesh.loop_triangles):,} triangles", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    args.work.mkdir(parents=True, exist_ok=True)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = "NONE"
    bpy.context.scene.unit_settings.system = "METRIC"
    parts, strips = crest()
    mat = shaded_surface(args.work, atlas(args.work, strips))
    enamel = mat.copy()
    enamel.name = "Orpheum vitreous enamel with clearcoat"
    enamel["antId"] = ENAMEL_ID
    enamel_bsdf = enamel.node_tree.nodes.get("Principled BSDF")
    enamel_bsdf.inputs["Coat Weight"].default_value = .52
    enamel_bsdf.inputs["Coat Roughness"].default_value = .28
    collection = bpy.data.collections.new("Export")
    bpy.context.scene.collection.children.link(collection)
    mesh_from_castings(collection, mat, enamel, parts)
    bpy.ops.wm.save_as_mainfile(filepath=str(args.output), compress=True)


if __name__ == "__main__":
    main()
