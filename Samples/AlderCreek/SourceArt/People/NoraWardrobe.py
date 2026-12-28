"""Nora's short work shirt, folded cuffs and enamel shop badge."""

from bisect import bisect_left
from collections import Counter, defaultdict
from dataclasses import dataclass
from math import atan2, exp, hypot, tau

import bpy
import numpy as np
from mathutils import Vector

from PeopleMesh import Surface, bind_skin, make_object, tube_mesh


@dataclass
class Corner:
    key: object
    point: Vector
    uv: tuple
    weights: dict
    cut: str = ""


def trim_sleeve(corners, side, distance):
    result = []
    a = corners[-1]
    for b in corners:
        da, db = distance(a.point), distance(b.point)
        if (da > 0) != (db > 0):
            alpha = da / (da - db)
            weight = defaultdict(float)
            for corner, strength in ((a, 1 - alpha), (b, alpha)):
                for key, value in corner.weights.items():
                    weight[key] += value * strength
            edge = tuple(sorted((a.key, b.key), key=str))
            uv = tuple(a.uv[i] + (b.uv[i] - a.uv[i]) * alpha for i in range(2))
            result.append(Corner((side, edge), a.point.lerp(b.point, alpha), uv, weight, side))
        if db <= 0:
            result.append(b)
        a = b
    return result


def waistband(pants, center):
    mesh = pants.data
    use_count = Counter(tuple(sorted(edge)) for face in mesh.polygons for edge in face.edge_keys)
    boundary = {index for edge, count in use_count.items() if count == 1 for index in edge}
    top = max(mesh.vertices[index].co.z for index in boundary)
    profile = []
    for index in sorted(boundary):
        point = mesh.vertices[index].co
        if point.z >= top - .05:
            x, y = point.x - center.x, point.y - center.y
            profile.append((atan2(y, x), hypot(x, y), point.z))
    profile.sort()
    angles = [point[0] for point in profile]

    def tuck(point):
        x, y = point.x - center.x, point.y - center.y
        angle = atan2(y, x)
        right = bisect_left(angles, angle)
        left_angle, left_radius, left_z = profile[(right - 1) % len(profile)]
        right_angle, right_radius, right_z = profile[right % len(profile)]
        if right == 0:
            left_angle -= tau
        if right == len(profile):
            right_angle += tau
        weight = (angle - left_angle) / max(.00001, right_angle - left_angle)
        radius = left_radius + (right_radius - left_radius) * weight
        top = left_z + (right_z - left_z) * weight
        current = hypot(x, y)
        if current <= .0001:
            return point
        # Bring the placket inside the denim lip through a gradual four-centimetre transition.
        blend = max(0.0, min(1.0, (top + .050 - point.z) / .046))
        blend = blend * blend * (3.0 - 2.0 * blend)
        ratio = min(1.0, max(.0, radius - .009) / current)
        return Vector((center.x + x * (1.0 - blend * (1.0 - ratio)),
                       center.y + y * (1.0 - blend * (1.0 - ratio)), point.z))

    return tuck


def fitted_shirt(resident, source, blouse_island, fabric, pants):
    vertices, weights = source.fit(resident.shape, resident.ground, resident.factor, resident.source.weights)
    pelvis_center = resident.rig.data.bones["pelvis"].head_local
    pelvis = pelvis_center.z
    tuck = waistband(pants, pelvis_center)

    def tailored(point):
        waist = exp(-((point.z - pelvis - .18) / .095) ** 2)
        hem = exp(-((point.z - pelvis - .088) / .083) ** 2)
        shaped = Vector((point.x * (1.0 - .061 * waist - .066 * hem),
                         point.y * (1.0 - .025 * waist - .044 * hem), point.z - .060 * hem))
        return tuck(shaped) if abs(shaped.x) < .205 and shaped.z < pelvis + .145 else shaped

    sleeve = {}
    for side, sign in (("l", 1), ("r", -1)):
        bone = resident.rig.data.bones["upperarm_" + side]
        origin = bone.head_local
        direction = (bone.tail_local - origin).normalized()
        length = bone.length * .63
        sleeve[side] = (origin, direction, length, sign)

    vertices = [tailored(point) for point in vertices]
    points, faces, uvs, influences = [], [], [], []
    indices = {}
    edges = defaultdict(list)
    for _, ids, uv_ids in source.mesh.faces:
        if ids[0] not in blouse_island:
            continue
        face = [Corner(i, vertices[i], source.mesh.uv[uv], weights[i]) for i, uv in zip(ids, uv_ids, strict=True)]
        for side, (origin, direction, length, sign) in sleeve.items():
            # The arm cut stays outside the torso even though the rest arm slopes downward.
            def distance(point):
                return min((point - origin).dot(direction) - length, sign * (point.x - origin.x) - .028)

            face = trim_sleeve(face, side, distance)
            if len(face) < 3:
                break
        if len(face) < 3:
            continue
        polygon = []
        for corner in face:
            if corner.key not in indices:
                indices[corner.key] = len(points)
                points.append(corner.point)
                influences.append(corner.weights)
            polygon.append(indices[corner.key])
        faces.append(tuple(polygon))
        uvs.append(tuple(corner.uv for corner in face))
        for a, b in zip(face, face[1:] + face[:1], strict=True):
            if a.cut and a.cut == b.cut and (b.point - a.point).length > .0001:
                edges[a.cut].append((a, b))

    name = "Fitted coffeehouse shirt"
    shirt = make_object(name, resident.tag + ".fitted-coffeehouse-shirt", resident.export, points, faces, uvs, [fabric])
    bind_skin(shirt, resident.rig, influences)
    resident.parts.append(shirt)
    tint = resident.mat("Sea glass cuff facing", (.29, .52, .47), .83)
    seam = resident.mat("Ivory cuff fold", (.65, .78, .70), .85)
    for side, (origin, direction, length, _) in sleeve.items():
        folded_cuff(resident, side, edges[side], origin + direction * length, direction, [tint, seam])
    return shirt


def folded_cuff(resident, side, edges, center, direction, fabric):
    points, faces, uv, weights, materials = [], [], [], [], []
    for a, b in edges:
        start = len(points)
        radial = []
        for corner in (a, b):
            outward = corner.point - center
            radial.append((outward - direction * outward.dot(direction)).normalized())
        for along, folded in ((-.026, .002), (-.022, .005), (.009, .005), (.012, .001)):
            for corner, normal in zip((a, b), radial, strict=True):
                points.append(corner.point + direction * along + normal * folded)
                weights.append(corner.weights)
        for band in range(3):
            first = start + band * 2
            ids = (first, first + 1, first + 3, first + 2)
            coordinates = ((0, band / 3), (1, band / 3), (1, (band + 1) / 3), (0, (band + 1) / 3))
            normal = (points[ids[1]] - points[ids[0]]).cross(points[ids[3]] - points[ids[0]])
            if normal.dot(radial[0] + radial[1]) < 0:
                ids, coordinates = ids[::-1], coordinates[::-1]
            faces.append(ids)
            uv.append(coordinates)
            materials.append(0 if band == 1 else 1)
    if not points:
        raise ValueError("Nora sleeve lacked a continuous cuff edge")
    label = "Rolled sea salt cuff " + side.upper()
    obj = make_object(label, resident.tag + ".shirt-cuff-" + side, resident.export,
                      points, faces, uv, fabric, materials)
    bind_skin(obj, resident.rig, weights)
    resident.parts.append(obj)


def chest_badge(resident, shirt):
    surface = Surface(shirt)
    neck = resident.rig.data.bones["neck_01"].head_local.z
    x, z = .087, neck - .143
    emboss = resident.mat("Pale sea salt pocket welt", (.55, .74, .68), .91)
    border = [(.054, z - .037), (.116, z - .037), (.113, z - .082), (.084, z - .094), (.057, z - .081), (.054, z - .037)]
    seam = []
    for a, b in zip(border, border[1:]):
        for index in range(5):
            t = index / 5
            seam.append(surface.front(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, .002))
    seam.append(seam[0])
    points, faces, uv, _ = tube_mesh([(seam, [.00145] * len(seam), 0)], 6)
    pocket = make_object("Stitched chest pocket", resident.tag + ".shirt-pocket", resident.export, points, faces, uv, [emboss])
    bind_skin(pocket, resident.rig, [surface.weights_at(point) for point in points])
    resident.parts.append(pocket)

    glyphs = ("10001 11001 10101 10011 10001", "01110 10001 10001 10001 01110",
              "11110 10001 11110 10100 10010", "01110 10001 11111 10001 10001")
    pixels = np.full((24, 88, 4), (.020, .092, .102, 1.0), dtype=np.float32)
    pixels[[0, -1], :, :3] = (.46, .30, .16)
    pixels[:, [0, -1], :3] = (.46, .30, .16)
    for start, glyph in zip((10, 28, 46, 64), glyphs, strict=True):
        for y, row in enumerate(reversed(glyph.split())):
            for column, value in enumerate(row):
                if value == "1":
                    pixels[5 + 3 * y:8 + 3 * y, start + 3 * column:start + 3 * column + 3, :3] = (.96, .88, .67)
    image = bpy.data.images.new("Nora enamel shop badge", width=88, height=24, alpha=False)
    image["antId"] = resident.tag + ".image.shop-badge"
    image.pixels.foreach_set(pixels.reshape(-1))
    image.filepath_raw = str(resident.work / "Nora-enamel-shop-badge.png")
    image.file_format = "PNG"
    image.save()
    image.pack()
    enamel = resident.mat("Deep jade enamel badge", (.020, .092, .102), .62, image=image)
    corners = [surface.front(x + dx, z + dz, .0044) for dx, dz in ((-.024, -.007), (.024, -.007), (.024, .007), (-.024, .007))]
    badge = make_object("Nora enamel nameplate", resident.tag + ".shirt-badge", resident.export, corners,
                        [(0, 1, 2, 3)], [((0, 0), (1, 0), (1, 1), (0, 1))], [enamel])
    bind_skin(badge, resident.rig, [surface.weights_at(point) for point in corners])
    resident.parts.append(badge)
