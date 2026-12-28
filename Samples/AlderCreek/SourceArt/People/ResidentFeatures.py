"""Face refinement in bind space, with separate eyeball and upper lid tracks."""

import math
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector, Quaternion

from PeopleMesh import select, Surface
from PeopleSurface import pixels


def smooth(a, b, value):
    t = max(0, min(1, (value - a) / (b - a)))
    return t * t * (3 - 2 * t)


def refine_quads(obj, level=1):
    # Bake an actual subdivision before the deform modifier and keep the
    # original material boundaries, UV islands and normalized skin groups.
    select(obj)
    mod = obj.modifiers.new("Refined silhouette", "SUBSURF")
    mod.levels = mod.render_levels = level
    mod.boundary_smooth = "PRESERVE_CORNERS"
    obj.modifiers.move(len(obj.modifiers) - 1, 0)
    bpy.ops.object.modifier_apply(modifier=mod.name)


def pigments(name, obj, eye, output):
    """Project cheek, lip and eyelid pigment through the resident's actual UV islands."""
    material = obj.data.materials[0]
    graph = material.node_tree
    tex = next(
        node for node in graph.nodes if node.type == "TEX_IMAGE" and node.image.colorspace_settings.name == "sRGB"
    )
    old = tex.image
    image = pixels(old)
    h, w = image.shape[:2]
    uv = obj.data.uv_layers.active.data
    mesh = obj.data
    mesh.calc_loop_triangles()
    mouth_z = eye.z - {"Nora": 0.062, "June": 0.064, "Tess": 0.066}[name]
    makeup = {"Nora": (0.31, 0.052, 0.037), "June": (0.483, 0.116, 0.104), "Tess": (0.414, 0.046, 0.038)}[name]
    for tri in mesh.loop_triangles:
        p = mesh.vertices[tri.vertices[0]].co
        if abs(p.x) > 0.097 or p.y > eye.y + 0.04 or not -0.13 < p.z - eye.z < 0.081:
            continue
        coords = np.array([tuple(mesh.vertices[i].co) for i in tri.vertices])
        points = np.array([tuple(uv[i].uv) for i in tri.loops]) * [w, h]
        x0, y0 = np.maximum(0, np.floor(points.min(axis=0)).astype(int))
        x1, y1 = np.minimum([w, h], np.ceil(points.max(axis=0)).astype(int))
        if x1 <= x0 or y1 <= y0:
            continue
        a, b, c = points
        left, right = b - a, c - a
        det = left[0] * right[1] - left[1] * right[0]
        if abs(det) < 1e-7:
            continue
        v, u = np.ogrid[y0:y1, x0:x1]
        dx, dy = u + 0.5 - a[0], v + 0.5 - a[1]
        t = (dx * right[1] - dy * right[0]) / det
        r = (dy * left[0] - dx * left[1]) / det
        inside = (t >= 0) & (r >= 0) & (t + r <= 1)
        if not inside.any():
            continue
        pos = coords[0] + t[inside, None] * (coords[1] - coords[0]) + r[inside, None] * (coords[2] - coords[0])
        x, z = np.abs(pos[:, 0]), pos[:, 2]
        mask = np.clip((eye.y + 0.022 - pos[:, 1]) / 0.029, 0, 1)
        color = image[y0:y1, x0:x1, :3][inside]
        blush = np.exp(-(((x - 0.044) / 0.022) ** 2) - ((z - eye.z + 0.023) / 0.016) ** 2) * mask
        color *= 1 + blush[:, None] * np.array([0.093, -0.106, -0.062])
        lid = np.exp(-(((x - abs(eye.x)) / 0.022) ** 4) - ((z - eye.z - 0.008) / 0.0048) ** 2) * mask
        color *= 1 - lid[:, None] * [0.156, 0.196, 0.174]
        # Follow the curvature of the relaxed lips, retaining the original fine skin texture.
        sz = np.clip(x / 0.027, 0, 1)
        center = mouth_z + 0.0019 * sz**2
        cupid = 0.0016 * np.exp(-(((x - 0.006) / 0.0038) ** 2))
        half = np.maximum(0.0002, 0.0078 * (1 - sz**1.7) + cupid)
        lips = np.clip((1.18 - np.abs(z - center) / half) * 3.6, 0, 1) * np.clip((0.027 - x) / 0.004, 0, 1) * mask
        brightness = np.clip(np.mean(color, axis=1) * 3.1, 0.15, 1.12)
        color += lips[:, None] * 0.49 * (np.array(makeup) * brightness[:, None] - color)
        image[y0:y1, x0:x1, :3][inside] = np.clip(color, 0, 1)
    new = bpy.data.images.new(name + " complexion", width=w, height=h, alpha=False)
    new.colorspace_settings.name = "sRGB"
    new.pixels.foreach_set(image.ravel())
    new.filepath_raw = str(output / (name + "-complexion.png"))
    new.file_format = "PNG"
    new.save()
    new.pack()
    new.filepath_raw = "//textures/" + name + "-complexion.png"
    new["antId"] = "alder-creek.people." + name.lower() + ".skin-colour"
    tex.image = new
    mix = next(n for n in graph.nodes if n.type == "MIX")
    mix.inputs[7].default_value = (
        *{"Nora": (0.972, 0.913, 0.855), "June": (0.939, 0.826, 0.752), "Tess": (0.948, 0.826, 0.756)}[name],
        1,
    )
    mat = graph.nodes.get("Principled BSDF")
    mat.inputs["Specular IOR Level"].default_value = 0.34
    material["antDiffuseWrap"] = 0.36
    normal = next(n for n in graph.nodes if n.type == "NORMAL_MAP")
    normal.inputs["Strength"].default_value = 0.205


def face_rig(rig, name, centers):
    select(rig)
    bpy.ops.object.mode_set(mode="EDIT")
    for suffix, center in centers.items():
        for stem in ("gaze", "blink"):
            joint = rig.data.edit_bones.new(stem + "_" + suffix)
            joint.parent = rig.data.edit_bones["head"]
            joint.head = center
            joint.tail = center + Vector((0, 0.022, 0))
            joint.roll = 0
    bpy.ops.object.mode_set(mode="OBJECT")
    anim = rig.animation_data
    old = anim.action
    for track in anim.nla_tracks:
        strip = track.strips[0]
        action = strip.action
        anim.action = action
        anim.action_slot = strip.action_slot
        length = round(strip.action_frame_end)
        mid = {"Nora": 0.72, "June": 0.65, "Tess": 0.56}[name]
        if action.name != "Idle":
            mid = 0.844
        for frame in range(length + 1):
            t = frame / length
            # Downstroke is faster. Eyelids share a phase with slight left/right asymmetry.
            for i, suffix in enumerate(centers):
                blink = rig.pose.bones["blink_" + suffix]
                gaze = rig.pose.bones["gaze_" + suffix]
                d = frame - length * mid - 0.16 * i
                close = 0 if action.name == "WalkInPlace" else smooth(-2.35, 0, d) * (1 - smooth(0.6, 4.1, d))
                distance = {"Nora": 0.0105, "June": 0.0089, "Tess": 0.0104}[name]
                blink.location = (0, -0.0018 * close, -distance * close)
                blink.keyframe_insert("location", frame=frame, group=blink.name)
                gaze.rotation_mode = "QUATERNION"
                look = smooth(0.13, 0.19, t) * (1 - smooth(0.57, 0.64, t))
                yaw = 0.023 * math.sin(math.tau * t) - 0.064 * look
                pitch = 0.024 * math.sin(math.tau * t) + 0.052 * close
                gaze.rotation_quaternion = Quaternion((0, 0, 1), yaw) @ Quaternion((1, 0, 0), pitch)
                gaze.keyframe_insert("rotation_quaternion", frame=frame, group=gaze.name)
        for layer in action.layers:
            for slot in layer.strips:
                for bag in slot.channelbags:
                    for curve in bag.fcurves:
                        if "blink_" in curve.data_path or "gaze_" in curve.data_path:
                            for key in curve.keyframe_points:
                                key.interpolation = "LINEAR"
    anim.action = old
    bpy.context.scene.frame_set(0)


def bind_lids(obj, centers, lashes=False):
    groups = {k: obj.vertex_groups.new(name="blink_" + k) for k in centers}
    head = obj.vertex_groups.get("head")
    for vertex in obj.data.vertices:
        p = vertex.co
        key = "l" if p.x >= 0 else "r"
        delta = p - centers[key]
        if abs(delta.x) > 0.022 or delta.y > 0.003 or not -0.002 < delta.z < 0.02:
            continue
        falloff = 1 - smooth(0.009, 0.019, abs(delta.x))
        weight = falloff * smooth(-0.0018, 0.0016, delta.z) * (1 - smooth(0.006, 0.016, delta.z))
        if lashes:
            weight = falloff * smooth(-0.0018, 0.0016, delta.z)
        if weight < 0.001:
            continue
        available = next((item.weight for item in vertex.groups if item.group == head.index), 0)
        if available <= 0:
            continue
        groups[key].add([vertex.index], available * weight, "REPLACE")
        head.add([vertex.index], available * (1 - weight), "REPLACE")


def refine_face(name, objects, rig, work):
    skin, eyes = objects["skin"], objects["eyeballs"]
    centers = {}
    for side, suffix in ((1, "l"), (-1, "r")):
        points = [v.co for v in eyes.data.vertices if v.co.x * side > 0]
        centers[suffix] = sum(points, Vector((0, 0, 0))) / len(points)
    eye = centers["l"]
    face_rig(rig, name, centers)
    for side, suffix in ((1, "l"), (-1, "r")):
        group = eyes.vertex_groups.new(name="gaze_" + suffix)
        ids = []
        yaw = {"Nora": 0.222, "June": -0.057, "Tess": -0.065}[name] - 0.018 * side
        rot = Quaternion((0, 0, 1), yaw) @ Quaternion(
            (1, 0, 0), {"Nora": -0.085, "June": 0, "Tess": -0.024}[name]
        )
        for v in eyes.data.vertices:
            if v.co.x * side > 0:
                v.co = centers[suffix] + rot @ (v.co - centers[suffix])
                ids.append(v.index)
        for old in eyes.vertex_groups:
            if old != group:
                old.remove(ids)
        group.add(ids, 1, "REPLACE")
    ocular = eyes.data.materials[0].node_tree
    mat = ocular.nodes.get("Principled BSDF")
    mat.inputs["Roughness"].default_value = 0.233
    mat.inputs["Coat Weight"].default_value = 0.65
    mat.inputs["Coat Roughness"].default_value = 0.136
    mat.inputs["Specular IOR Level"].default_value = 0.375
    ocular.nodes.get("Principled BSDF").inputs["Base Color"].links[0].from_node.inputs[7].default_value = (
        0.91,
        0.903,
        0.856,
        1,
    )
    for v in skin.data.vertices:
        x, y, z = v.co
        if abs(x) > 0.085 or y > eye.y + 0.02:
            continue
        corner = math.exp(-(((abs(x) - 0.022) / 0.012) ** 2) - ((z - eye.z + 0.063) / 0.014) ** 2)
        cheek = math.exp(-(((abs(x) - 0.041) / 0.023) ** 2) - ((z - eye.z + 0.038) / 0.015) ** 2)
        v.co.z += corner * 0.0047 + cheek * 0.0014
        v.co.y += corner * 0.0014 - cheek * 0.0021
    pigments(name, skin, eye, work)
    brows = objects["eyebrows"]
    for v in brows.data.vertices:
        x = abs(v.co.x)
        v.co.z += 0.0029 * math.exp(-(((x - 0.015) / 0.012) ** 2))
    browmat = brows.data.materials[0]
    next(n for n in browmat.node_tree.nodes if n.type == "MATH").inputs[1].default_value = (
        0.24 if name == "Nora" else 0.405
    )
    for ob in (brows, objects["eyelashes"]):
        mat = ob.data.materials[0]
        shader = mat.node_tree.nodes.get("Principled BSDF")
        shader.inputs["Specular IOR Level"].default_value = 0.09
        if ob != brows:
            next(n for n in mat.node_tree.nodes if n.type == "MATH").inputs[1].default_value = 0.62
    refine_quads(skin)
    refine_quads(eyes)
    bind_lids(skin, centers)
    bind_lids(objects["eyelashes"], centers, True)
    return eye
