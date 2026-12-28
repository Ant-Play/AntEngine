"""Create a temporary, normalized skin for a Blender export collection that opts in."""

from contextlib import contextmanager

import bpy


ANIMATION_OPTIONS = {
    "export_animations": True,
    "export_animation_mode": "ACTIONS",
    "export_force_sampling": True,
    "export_anim_slide_to_zero": True,
    "export_anim_single_armature": True,
    "export_all_influences": False,
    "export_morph": False,
}


def merge_settings(collection):
    if collection is None or "antMergeSkin" not in collection:
        return None
    merge = collection["antMergeSkin"]
    if type(merge) is not bool and not (type(merge) is int and merge in (0, 1)):
        raise ValueError(f"{collection.name}: antMergeSkin must be a boolean")
    if not merge:
        return None
    identity = collection.get("antId")
    if (not isinstance(identity, str) or not identity or identity != identity.strip() or
            any(ord(character) < 32 or ord(character) == 127 for character in identity)):
        raise ValueError(f"{collection.name}: antMergeSkin requires a nonempty single-line antId")
    name = collection.get("antName", collection.name)
    if not isinstance(name, str) or not name.strip():
        raise ValueError(f"{collection.name}: antName must be a nonempty string")
    return identity, name


def normalized_weights(mesh, rig):
    deform = {bone.name for bone in rig.data.bones if bone.use_deform}
    groups = tuple(mesh.vertex_groups)
    for vertex in mesh.data.vertices:
        assigned = [(item.group, item.weight) for item in vertex.groups]
        allowed = [(index, weight) for index, weight in assigned if weight > 0 and groups[index].name in deform]
        if not allowed:
            raise ValueError(f"{mesh.name}: vertex {vertex.index} has no positive deform bone weight")
        if len(allowed) == len(assigned) and len(allowed) <= 4 and abs(sum(weight for _, weight in allowed) - 1) < 1e-5:
            continue
        strongest = sorted(allowed, key=lambda entry: (-entry[1], groups[entry[0]].name))[:4]
        total = sum(weight for _, weight in strongest)
        for index, _ in assigned:
            groups[index].remove([vertex.index])
        for index, weight in strongest:
            groups[index].add([vertex.index], weight / total, "REPLACE")


@contextmanager
def merged_selection(collection, settings):
    identity, name = settings
    source_objects = list(collection.all_objects)
    rigs = [obj for obj in source_objects if obj.type == "ARMATURE"]
    if len(rigs) != 1:
        raise ValueError(f"{collection.name}: antMergeSkin requires one armature in the export collection")
    rig = rigs[0]
    meshes = [obj for obj in source_objects if obj.type == "MESH"]
    if not meshes:
        raise ValueError(f"{collection.name}: antMergeSkin requires at least one mesh")
    render_uvs = set()
    for mesh in meshes:
        armatures = [modifier for modifier in mesh.modifiers if modifier.type == "ARMATURE"]
        if len(armatures) != 1 or armatures[0].object != rig:
            raise ValueError(f"{mesh.name}: expected one Armature modifier using {rig.name}")
        unapplied = next((modifier for modifier in mesh.modifiers if modifier.type != "ARMATURE"), None)
        if unapplied:
            raise ValueError(f"{mesh.name}: apply {unapplied.name} before merging a skin")
        if mesh.data.shape_keys:
            raise ValueError(f"{mesh.name}: bake shape keys before merging a skin")
        animation = mesh.animation_data
        if animation and (animation.action or animation.nla_tracks or animation.drivers):
            raise ValueError(f"{mesh.name}: bake object animation to the armature before merging a skin")
        layers = mesh.data.uv_layers
        render_uv = next((uv for uv in layers if uv.active_render), layers.active)
        if render_uv:
            render_uvs.add(render_uv.name)
    if len(render_uvs) > 1:
        raise ValueError(f"{collection.name}: merged skin parts must use the same render UV layer name")

    context = bpy.context
    if context.mode != "OBJECT":
        raise ValueError("Skin merging requires Object Mode")
    previous_selection = tuple(context.selected_objects)
    previous_active = context.view_layer.objects.active
    scratch = bpy.data.collections.new("Ant temporary skin export")
    context.scene.collection.children.link(scratch)
    mesh_names = []
    try:
        bpy.ops.object.select_all(action="DESELECT")
        for source in meshes:
            clone = source.copy()
            clone.data = source.data.copy()
            mesh_names.append(clone.data.name)
            scratch.objects.link(clone)
            clone.parent = None
            clone.matrix_world = source.matrix_world.copy()
            clone.animation_data_clear()
            clone.modifiers.clear()
            clone.hide_viewport = False
            clone.hide_select = False
            clone.hide_set(False)
            clone.select_set(True)

        data = bpy.data.meshes.new(name)
        mesh_names.append(data.name)
        mesh = bpy.data.objects.new(name, data)
        scratch.objects.link(mesh)
        mesh.matrix_world = rig.matrix_world.copy()
        mesh.select_set(True)
        context.view_layer.objects.active = mesh
        if "FINISHED" not in bpy.ops.object.join():
            raise RuntimeError(f"Could not merge the meshes in {collection.name}")
        mesh["antId"] = identity
        mesh.data["antId"] = identity + ".mesh"
        if render_uvs:
            # An empty join destination gains the copied UV layer without an active or render UV.
            layer = mesh.data.uv_layers[next(iter(render_uvs))]
            mesh.data.uv_layers.active = layer
            layer.active_render = True
        if any(polygon.loop_total > 4 for polygon in mesh.data.polygons):
            triangulate = mesh.modifiers.new("Ant export triangulation", "TRIANGULATE")
            triangulate.min_vertices = 5
            if hasattr(triangulate, "keep_custom_normals"):
                triangulate.keep_custom_normals = True
            bpy.ops.object.modifier_apply(modifier=triangulate.name)
        normalized_weights(mesh, rig)
        mesh.parent = rig
        mesh.matrix_world = rig.matrix_world.copy()
        armature = mesh.modifiers.new("Ant merged deformation skin", "ARMATURE")
        armature.object = rig
        rig.select_set(True)
        if not rig.select_get():
            raise ValueError(f"{rig.name}: the export armature must be selectable")
        yield (mesh, rig)
    finally:
        for obj in list(scratch.objects):
            bpy.data.objects.remove(obj, do_unlink=True)
        bpy.data.collections.remove(scratch)
        for mesh_name in mesh_names:
            data = bpy.data.meshes.get(mesh_name)
            if data is not None and data.users == 0:
                bpy.data.meshes.remove(data)
        bpy.ops.object.select_all(action="DESELECT")
        for obj in previous_selection:
            obj.select_set(True)
        context.view_layer.objects.active = previous_active
