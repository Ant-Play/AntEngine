"""Small mesh authoring tools for the storefront sources. Coordinates are meters, facade at Y=0."""

import math
from pathlib import Path

import bpy
from mathutils import Vector


class Part:
    def __init__(self, name, key, tex_period=1.6):
        self.name, self.key, self.period = name, key, tex_period
        self.vertices, self.faces, self.styles, self.materials = [], [], [], []

    def face(self, ids, material, smooth=False, uv=None):
        if material not in self.materials:
            self.materials.append(material)
        self.faces.append(tuple(ids))
        self.styles.append((self.materials.index(material), smooth, uv))

    def box(self, center, size, material):
        x, y, z = center
        a, b, c = (t / 2 for t in size)
        start = len(self.vertices)
        self.vertices.extend((x + i * a, y + j * b, z + k * c) for i, j, k in (
            (-1, -1, -1), (1, -1, -1), (1, 1, -1), (-1, 1, -1), (-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)))
        for indices in ((3, 2, 1, 0), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)):
            self.face((start + i for i in indices), material)

    def panel(self, corners, material, uv=None):
        start = len(self.vertices)
        self.vertices.extend(corners)
        self.face(range(start, start + len(corners)), material, uv=uv)

    def emboss(self, outline, front, depth, material):
        """Closed XZ silhouette in CCW order when seen from the street."""
        start, n = len(self.vertices), len(outline)
        self.vertices.extend((x, y, z) for y in (front, front + depth) for x, z in outline)
        self.face((start + i for i in range(n)), material)
        self.face((start + n + i for i in reversed(range(n))), material)
        for i in range(n):
            j = (i + 1) % n
            self.face((start + i, start + n + i, start + n + j, start + j), material)

    def tube(self, path, radius, material, sides=12):
        points = [Vector(p) for p in path]
        start = len(self.vertices)
        direction = (points[1] - points[0]).normalized()
        reference = direction.orthogonal().normalized()
        for i, point in enumerate(points):
            tangent = (points[min(i + 1, len(points) - 1)] - points[max(0, i - 1)]).normalized()
            reference = (reference - reference.dot(tangent) * tangent).normalized()
            if reference.length_squared < .5:
                reference = tangent.orthogonal().normalized()
            cross = tangent.cross(reference)
            for section in range(sides):
                angle = 2 * math.pi * section / sides
                self.vertices.append(tuple(point + radius * (reference * math.cos(angle) + cross * math.sin(angle))))
        for ring in range(len(points) - 1):
            r = start + ring * sides
            for i in range(sides):
                j = (i + 1) % sides
                self.face((r + i, r + j, r + sides + j, r + sides + i), material, smooth=True)
        self.face((start + i for i in reversed(range(sides))), material)
        self.face((start + (len(points) - 1) * sides + i for i in range(sides)), material)

    def turned(self, center, profile, material, sides=40):
        """Radius/height profile ascending around the Z axis."""
        x, y, z = center
        start = len(self.vertices)
        for radius, height in profile:
            for i in range(sides):
                a = math.tau * i / sides
                self.vertices.append((x + radius * math.cos(a), y + radius * math.sin(a), z + height))
        for row in range(len(profile) - 1):
            ring = start + row * sides
            for i in range(sides):
                j = (i + 1) % sides
                self.face((ring + i, ring + j, ring + sides + j, ring + sides + i), material, smooth=True,
                          uv=((i / sides, profile[row][1]), ((i + 1) / sides, profile[row][1]),
                              ((i + 1) / sides, profile[row + 1][1]), (i / sides, profile[row + 1][1])))
        self.face((start + i for i in reversed(range(sides))), material)
        self.face((start + (len(profile) - 1) * sides + i for i in range(sides)), material)

    def finish(self, collection, bevel=0, virtual=False):
        mesh = bpy.data.meshes.new(self.name)
        mesh.from_pydata(self.vertices, [], self.faces)
        mesh.update()
        for material in self.materials:
            mesh.materials.append(material)
        uv = mesh.uv_layers.new(name="Surface UV")
        for face, (material, smooth, authored) in zip(mesh.polygons, self.styles):
            face.material_index = material
            face.use_smooth = smooth
            normal = face.normal
            plane = max(range(3), key=lambda n: abs(normal[n]))
            axes = ((1, 2), (0, 2), (0, 1))[plane]
            for i, loop in enumerate(face.loop_indices):
                p = self.vertices[mesh.loops[loop].vertex_index]
                uv.data[loop].uv = authored[i] if authored else (p[axes[0]] / self.period, p[axes[1]] / self.period)
        obj = bpy.data.objects.new(self.name, mesh)
        collection.objects.link(obj)
        obj["antId"] = self.key
        if virtual:
            obj["antVirtualGeometry"] = True
        if bevel:
            mod = obj.modifiers.new("Edge catchlights", "BEVEL")
            mod.width, mod.segments, mod.limit_method = bevel, 3, "ANGLE"
            mod.harden_normals = True
            mod = obj.modifiers.new("Plane normals", "WEIGHTED_NORMAL")
            mod.keep_sharp = True
        return obj


def lettering(collection, name, key, words, center, height, width, mat, font="BebasNeue-Regular", depth=.018):
    curve = bpy.data.curves.new(name, "FONT")
    curve.body = words
    curve.font = bpy.data.fonts.load(str(Path(__file__).parent / "Fonts" / (font + ".ttf")), check_existing=True)
    curve.align_x, curve.align_y = "CENTER", "CENTER"
    curve.extrude, curve.bevel_depth, curve.bevel_resolution = depth, min(depth * .30, .008), 2
    curve.resolution_u = 12
    obj = bpy.data.objects.new(name, curve)
    collection.objects.link(obj)
    curve.materials.append(mat)
    bpy.context.view_layer.update()
    low, high = obj.bound_box[0], obj.bound_box[6]
    scale = min(width / max(high[0] - low[0], .001), height / max(high[1] - low[1], .001))
    obj.scale = (scale, scale, 1)
    obj.rotation_euler.x = math.pi / 2
    obj.location = center
    obj["antId"] = key
    return obj


def camera(name, location, target, lens=35):
    data = bpy.data.cameras.new(name)
    data.lens = lens
    obj = bpy.data.objects.new(name, data)
    bpy.context.scene.collection.objects.link(obj)
    obj.location = location
    obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()
    return obj


def area(name, location, target, energy, size, color):
    data = bpy.data.lights.new(name, "AREA")
    data.energy, data.shape, data.size, data.color = energy, "DISK", size, color
    obj = bpy.data.objects.new(name, data)
    bpy.context.scene.collection.objects.link(obj)
    obj.location = location
    obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()
    return obj
