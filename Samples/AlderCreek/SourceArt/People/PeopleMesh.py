"""Mesh, proxy, and skinning helpers for the Alder Creek Blender sources."""

from collections import defaultdict
from dataclasses import dataclass
import gzip
import json
import math
from pathlib import Path
import zipfile

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree


@dataclass
class Wavefront:
    vertices: list
    uv: list
    faces: list
    groups: dict


def read_obj(text):
    mesh = Wavefront([], [], [], defaultdict(set))
    group = "default"
    for line in text.splitlines():
        parts = line.split()
        if not parts:
            continue
        token, *values = parts
        if token == "v":
            mesh.vertices.append(Vector(tuple(map(float, values[:3]))))
        elif token == "vt":
            mesh.uv.append(tuple(map(float, values[:2])))
        elif token == "g":
            group = values[0]
        elif token == "f":
            corners = [item.split("/") for item in values]
            ids = tuple(int(item[0]) - 1 for item in corners)
            uv = tuple(int(item[1]) - 1 if len(item) > 1 and item[1] else -1 for item in corners)
            mesh.faces.append((group, ids, uv))
            mesh.groups[group].update(ids)
    return mesh


class HumanSource:
    def __init__(self, archive):
        self.zip = zipfile.ZipFile(archive)
        root = self.zip.namelist()[0]
        self.prefix = root + "src/mpfb/data/"
        self.body = read_obj(self.text("3dobjs/base.obj"))
        self.rig = json.loads(self.text("rigs/standard/rig.game_engine.json"))
        self.weights = [defaultdict(float) for _ in self.body.vertices]
        for bone, entries in json.loads(self.text("rigs/standard/weights.game_engine.json"))["weights"].items():
            for vertex, weight in entries:
                if weight > 0:
                    self.weights[vertex][bone] = weight

    def text(self, path):
        return self.zip.read(self.prefix + path).decode("utf-8")

    def shape(self, targets):
        points = [vertex.copy() for vertex in self.body.vertices]
        for name, value in targets.items():
            source = gzip.decompress(self.zip.read(self.prefix + "targets/" + name + ".target.gz"))
            for line in source.decode("utf-8").splitlines():
                parts = line.split()
                if not parts or parts[0].startswith("#"):
                    continue
                vertex, *values = parts
                points[int(vertex)] += Vector(tuple(map(float, values))) * value
        return points


def average(points):
    points = list(points)
    return sum(points, Vector((0.0, 0.0, 0.0))) / len(points)


def world_point(point, ground, factor):
    return Vector((point.x, -point.z, point.y - ground)) * factor


def select(obj):
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj


def make_object(name, tag, collection, vertices, faces, uv=None, materials=None, face_materials=None):
    mesh = bpy.data.meshes.new(name)
    mesh["antId"] = tag + ".mesh"
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    if materials:
        for material in materials:
            mesh.materials.append(material)
    if uv:
        layer = mesh.uv_layers.new(name="UVMap")
        for polygon, corners in zip(mesh.polygons, uv, strict=True):
            for index, xy in zip(polygon.loop_indices, corners, strict=True):
                layer.data[index].uv = xy
    for polygon in mesh.polygons:
        polygon.use_smooth = True
        if face_materials:
            polygon.material_index = face_materials[polygon.index]
    obj = bpy.data.objects.new(name, mesh)
    obj["antId"] = tag
    collection.objects.link(obj)
    return obj


def subgroup(mesh, raw_vertices, faces):
    used = sorted({i for _, indices, _ in faces for i in indices})
    remap = {old: new for new, old in enumerate(used)}
    polygon = [tuple(remap[i] for i in ids) for _, ids, _ in faces]
    uv = [tuple(mesh.uv[i] if i >= 0 else (0.0, 0.0) for i in corners) for _, _, corners in faces]
    return used, [raw_vertices[i] for i in used], polygon, uv


def bind_skin(obj, rig, weights):
    obj.parent = rig
    modifier = obj.modifiers.new("Normalized 4-weight deform skin", "ARMATURE")
    modifier.object = rig
    groups = {}
    for index, values in enumerate(weights):
        strongest = sorted(((key, weight) for key, weight in values.items() if weight > 0.0002),
                           key=lambda item: (-item[1], item[0]))[:4]
        if not strongest:
            strongest = [("head", 1.0)]
        total = sum(weight for _, weight in strongest)
        for name, weight in strongest:
            if name not in groups:
                groups[name] = obj.vertex_groups.new(name=name)
            groups[name].add([index], weight / total, "REPLACE")


def make_rig(name, tag, collection, human, shape, ground, factor):
    armature = bpy.data.armatures.new(name + " Deformation Rig")
    rig = bpy.data.objects.new(name + " Rig", armature)
    rig["antId"] = tag + ".rig"
    rig.show_in_front = True
    armature.display_type = "STICK"
    collection.objects.link(rig)
    select(rig)
    bpy.ops.object.mode_set(mode="EDIT")

    def resolve(item):
        ids = human.body.groups[item["cube_name"]] if item["strategy"] == "CUBE" else item["vertex_indices"]
        return world_point(average(shape[index] for index in ids), ground, factor)

    for bone, definition in human.rig.items():
        made = armature.edit_bones.new(bone)
        made.head = resolve(definition["head"])
        made.tail = resolve(definition["tail"])
        made.roll = definition["roll"]
    for bone, definition in human.rig.items():
        if definition["parent"]:
            child = armature.edit_bones[bone]
            child.parent = armature.edit_bones[definition["parent"]]
            child.use_connect = definition["use_connect"] and (child.head - child.parent.tail).length < 0.0001
    bpy.ops.object.mode_set(mode="OBJECT")
    for bone in rig.pose.bones:
        bone.rotation_mode = "QUATERNION"
    return rig


def material(name, tag, color, roughness, metal=0.0, image=None, normal=None):
    mat = bpy.data.materials.new(name)
    mat["antId"] = tag
    mat.use_nodes = True
    mat.diffuse_color = (*color, 1.0)
    shader = mat.node_tree.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (*color, 1.0)
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Metallic"].default_value = metal
    if image:
        tex = mat.node_tree.nodes.new("ShaderNodeTexImage")
        tex.image = image
        tex.location = (-450, 100)
        mat.node_tree.links.new(tex.outputs["Color"], shader.inputs["Base Color"])
    if normal:
        tex = mat.node_tree.nodes.new("ShaderNodeTexImage")
        tex.image = normal
        tex.location = (-550, -250)
        remap = mat.node_tree.nodes.new("ShaderNodeNormalMap")
        remap.inputs["Strength"].default_value = 0.52
        remap.location = (-250, -250)
        mat.node_tree.links.new(tex.outputs["Color"], remap.inputs["Color"])
        mat.node_tree.links.new(remap.outputs["Normal"], shader.inputs["Normal"])
    return mat


def load_texture(path, linear=False):
    texture = bpy.data.images.load(str(path), check_existing=True)
    if linear:
        texture.colorspace_settings.name = "Non-Color"
    texture.pack()
    return texture


def connected_components(mesh):
    neighbors = [set() for _ in mesh.vertices]
    for _, ids, _ in mesh.faces:
        for index in ids:
            neighbors[index].update(ids)
    remaining = set(range(len(neighbors)))
    result = []
    while remaining:
        root = min(remaining)
        cluster = {root}
        remaining.remove(root)
        pending = [root]
        while pending:
            new = neighbors[pending.pop()] & remaining
            remaining.difference_update(new)
            cluster.update(new)
            pending.extend(sorted(new))
        result.append(cluster)
    return result


class Proxy:
    def __init__(self, directory):
        directory = Path(directory)
        name = directory.name
        self.mesh = read_obj((directory / (name + ".obj")).read_text(encoding="utf-8"))
        self.groups = connected_components(self.mesh)
        self.scale = {}
        self.points = []
        self.hide = set()
        mode = "header"
        for line in (directory / (name + ".mhclo")).read_text(encoding="utf-8").splitlines():
            parts = line.split()
            if not parts or parts[0].startswith("#"):
                continue
            tag, *fields = parts
            if tag == "verts":
                mode = "vertices"
            elif tag == "delete_verts":
                mode = "hide"
            elif tag in ("x_scale", "y_scale", "z_scale"):
                self.scale["xyz".index(tag[0])] = (int(fields[0]), int(fields[1]), float(fields[2]))
            elif mode == "vertices" and tag.isdecimal():
                if len(parts) == 1:
                    self.points.append(((int(tag),), (1.0,), (0.0, 0.0, 0.0)))
                else:
                    self.points.append((tuple(map(int, parts[:3])), tuple(map(float, parts[3:6])),
                                        tuple(map(float, parts[6:9]))))
            elif mode == "hide" and tag.isdecimal():
                index = 0
                while index < len(parts):
                    begin = int(parts[index])
                    if index + 2 < len(parts) and parts[index + 1] == "-":
                        self.hide.update(range(begin, int(parts[index + 2]) + 1))
                        index += 3
                    else:
                        self.hide.add(begin)
                        index += 1
        if len(self.points) != len(self.mesh.vertices):
            raise ValueError(f"{name}: source vertex and proxy mapping lengths differ")

    def fit(self, shape, ground, factor, source_weights):
        scale = [1.0, 1.0, 1.0]
        for axis, (a, b, reference) in self.scale.items():
            scale[axis] = abs(shape[a][axis] - shape[b][axis]) / reference
        vertices, weights = [], []
        for indices, ratios, delta in self.points:
            local = Vector(tuple(delta[axis] * scale[axis] for axis in range(3)))
            blended = defaultdict(float)
            for index, weight in zip(indices, ratios, strict=True):
                local += shape[index] * weight
                for bone, value in source_weights[index].items():
                    blended[bone] += value * max(0.0, weight)
            vertices.append(world_point(local, ground, factor))
            weights.append(blended)
        return vertices, weights


class Surface:
    def __init__(self, obj):
        vertices = [point.co.copy() for point in obj.data.vertices]
        self.bvh = BVHTree.FromPolygons(vertices, [tuple(p.vertices) for p in obj.data.polygons])
        self.kd = KDTree(len(vertices))
        for i, point in enumerate(vertices):
            self.kd.insert(point, i)
        self.kd.balance()
        self.obj = obj

    def front(self, x, z, offset=0.002):
        location, normal, _, _ = self.bvh.ray_cast(Vector((x, -1, z)), Vector((0, 1, 0)), 2.0)
        if location is None:
            raise ValueError(f"No fabric surface beneath {self.obj.name} detail at x={x}, z={z}")
        return location + normal * offset

    def weights_at(self, point):
        _, vertex, _ = self.kd.find(point)
        return {self.obj.vertex_groups[item.group].name: item.weight for item in self.obj.data.vertices[vertex].groups}


def tube_mesh(curves, sides):
    vertices, faces, uv, materials = [], [], [], []
    for points, radii, material_id in curves:
        base = len(vertices)
        previous_u = None
        for index, (point, radius) in enumerate(zip(points, radii, strict=True)):
            tangent = (points[min(index + 1, len(points) - 1)] - points[max(index - 1, 0)]).normalized()
            if previous_u is None:
                axis = Vector((1, 0, 0)) if abs(tangent.x) < 0.88 else Vector((0, 1, 0))
                u = tangent.cross(axis).normalized()
            else:
                u = (previous_u - tangent * previous_u.dot(tangent)).normalized()
            v = tangent.cross(u)
            previous_u = u
            for side in range(sides):
                angle = 2 * math.pi * side / sides
                vertices.append(point + (u * math.cos(angle) + v * math.sin(angle)) * radius)
            if index > 0:
                for side in range(sides):
                    a = base + (index - 1) * sides
                    b = base + index * sides
                    following = (side + 1) % sides
                    faces.append((a + side, a + following, b + following, b + side))
                    y0, y1 = (index - 1) / (len(points) - 1), index / (len(points) - 1)
                    uv.append(((side / sides, y0), ((side + 1) / sides, y0),
                               ((side + 1) / sides, y1), (side / sides, y1)))
                    materials.append(material_id)
    return vertices, faces, uv, materials
