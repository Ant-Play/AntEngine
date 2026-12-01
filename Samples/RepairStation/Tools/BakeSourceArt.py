"""Rebuild the original Repair Station station kit, robot, and material maps."""

import json
import math
import struct
import zlib
from collections import defaultdict
from pathlib import Path

OUTPUT = Path(__file__).resolve().parents[1] / "SourceArt"
ENVIRONMENT_WIDTH, ENVIRONMENT_HEIGHT = 512, 256


def add(a, b):
    return tuple(x + y for x, y in zip(a, b))


def subtract(a, b):
    return tuple(x - y for x, y in zip(a, b))


def scale(vector, amount):
    return tuple(x * amount for x in vector)


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def normal(vector):
    return scale(vector, 1 / math.sqrt(dot(vector, vector)))


def gltf_vector(vector):
    return (vector[1], vector[2], -vector[0])


def gltf_quaternion(axis, angle):
    x, y, z = scale(axis, math.sin(angle / 2))
    return (-y, -z, x, math.cos(angle / 2))


def noise(x, y):
    value = ((x + 61) * 1720413743) ^ ((y + 131) * 1680890369)
    value = (value ^ (value >> 19)) * 374761393
    return ((value ^ (value >> 15)) & 255) / 255


def paint(x, y):
    grain = (noise(x // 2, y) - 0.5) * 0.10
    mill = 0.06 * math.sin(y * 0.72) + 0.04 * math.cos(x * 0.27)
    scuff = 0.10 if noise(x // 5, y * 17) > 0.982 else 0
    factor = 0.88 + grain + mill + scuff
    return tuple(min(255, round(v * factor)) for v in (231, 238, 242)) + (255,)


def warning(x, y):
    stripe = (x + y // 2) % 48 < 25
    graphite = (38, 38, 40)
    ochre = (235, 171, 38)
    factor = 0.9 + 0.10 * noise(x, y)
    return tuple(round(v * factor) for v in (ochre if stripe else graphite)) + (255,)


def tread_normal(x, y):
    # Low-amplitude brushed finish with chips, sampled as tangent-space normals.
    nx = 0.055 * math.sin(x * 0.34) + 0.042 * (noise(x, y) - 0.5)
    ny = 0.09 * math.sin(y * 0.75) + 0.03 * (noise(y, x) - 0.5)
    nz = math.sqrt(1 - nx * nx - ny * ny)
    return tuple(round((v * 0.5 + 0.5) * 255) for v in (nx, ny, nz)) + (255,)


def orm(x, y):
    return (
        249 - round(noise(x, y) * 19),
        124 + round(noise(x // 4, y) * 25),
        235 + round(noise(x, y // 7) * 20),
        255,
    )


def band(value, half_width, falloff):
    t = max(0.0, min(1.0, (half_width - abs(value)) / falloff))
    return t * t * (3 - 2 * t)


def station_environment(column, row):
    """Trace rays from the service hall into a linear radiance panorama."""
    azimuth = math.tau * ((column + 0.5) / ENVIRONMENT_WIDTH - 0.5)
    zenith = math.pi * (row + 0.5) / ENVIRONMENT_HEIGHT
    direction = (
        math.cos(azimuth) * math.sin(zenith),
        math.sin(azimuth) * math.sin(zenith),
        math.cos(zenith),
    )
    limits = (8.0, 4.2, 2.35 if direction[2] > 0 else 1.55)
    wall, distance = min(
        enumerate(limit / max(1e-12, abs(axis)) for limit, axis in zip(limits, direction)),
        key=lambda item: item[1],
    )
    x, y, z = scale(direction, distance)
    cyan = (0.36, 0.68, 0.88)
    amber = (0.99, 0.63, 0.24)
    if wall == 2 and z > 0:
        frame = max(band((x + 1.30) % 2.6 - 1.30, 0.15, 0.09), band(y, 0.09, 0.035))
        skylight = band(x - 0.6, 5.0, 0.55) * band(y, 1.65, 0.28) * (1 - 0.80 * frame)
        service_strip = band(abs(y) - 2.75, 0.28, 0.11) * band(x, 6.4, 0.42)
        rgb = add(
            scale((0.23, 0.30, 0.40), 1 - 0.35 * frame),
            add(scale(cyan, skylight * 0.62), scale(amber, service_strip * 0.58)),
        )
    elif wall == 2:
        seam = max(
            band((x + 1.0) % 2.0 - 1.0, 0.038, 0.022), band((y + 0.73) % 1.46 - 0.73, 0.045, 0.022)
        )
        blue_floor = math.exp(-(((x - 0.75) / 3.8) ** 2) - (y / 1.4) ** 2)
        side_glow = math.exp(-(((abs(y) - 2.8) / 0.85) ** 2)) * math.exp(-((x / 5.0) ** 2))
        rgb = add(
            scale((0.125, 0.145, 0.174), 1 - 0.35 * seam),
            add(scale(cyan, blue_floor * 0.15), scale(amber, side_glow * 0.15)),
        )
    elif wall == 1:
        mullion = band((x + 1.5) % 3.0 - 1.5, 0.16, 0.055)
        high_strip = band(z - 1.36, 0.23, 0.09) * band(x, 7.0, 0.42) * (1 - 0.90 * mullion)
        low_strip = band(z + 0.60, 0.10, 0.065) * band(x - 1.0, 4.6, 0.38)
        wash = math.exp(-(((z - 1.36) / 0.85) ** 2)) * band(x, 7.8, 0.85)
        rgb = add(
            scale((0.19, 0.25, 0.30), 1 - 0.29 * mullion),
            add(scale(amber, 0.70 * high_strip + 0.09 * wash), scale(cyan, low_strip * 0.35)),
        )
    else:
        portal = band(y, 1.35, 0.13) * band(z + 0.20, 1.26, 0.20)
        upper_tube = band(z - 1.66, 0.19, 0.10) * band(y, 3.6, 0.38)
        edge = band(abs(y) - 1.48, 0.09, 0.05) * band(z + 0.08, 1.35, 0.25)
        rgb = add(
            scale((0.205, 0.25, 0.30), 1 - 0.58 * portal),
            add(scale(cyan, upper_tube * 0.49), scale(amber, edge * 0.38)),
        )
    grain = 1 + (noise(round(x * 48 + y * 16), round(z * 48 + y * 39)) - 0.5) * 0.028
    return tuple(round(min(1.0, value * grain) * 255) for value in rgb) + (255,)


def write_png(name, width, height, material):
    def chunk(kind, data):
        payload = kind + data
        return struct.pack(">I", len(data)) + payload + struct.pack(">I", zlib.crc32(payload))

    pixels = b"".join(
        b"\x00" + bytes(channel for x in range(width) for channel in material(x, y))
        for y in range(height)
    )
    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(pixels, level=9))
        + chunk(b"IEND", b"")
    )
    (OUTPUT / name).write_bytes(png)


class Geometry:
    def __init__(self, name, asset_id, skinned=False):
        self.name = name
        self.asset_id = asset_id
        self.skinned = skinned
        self.primitives = defaultdict(lambda: ([], []))

    def face(
        self,
        positions,
        material,
        *,
        joint=0,
        normals=None,
        mirror=False,
        uv_scale=(1, 1),
        weights=None,
    ):
        dense, indices = self.primitives[material]
        first = len(dense)
        edge = subtract(positions[1], positions[0])
        side = subtract(positions[-1], positions[0])
        face_normal = normal(cross(edge, side))
        tangent_direction = normal(edge)
        if normals is None:
            normals = [face_normal] * len(positions)
        if len(positions) == 4:
            uv = [(0, 0), (1, 0), (1, 1), (0, 1)]
        else:
            # Project a convex polygon onto its own tangent plane.
            vertical = normal(cross(face_normal, tangent_direction))
            projected = [(dot(p, tangent_direction), dot(p, vertical)) for p in positions]
            low_u, low_v = (min(axis) for axis in zip(*projected))
            high_u, high_v = (max(axis) for axis in zip(*projected))
            uv = [
                ((u - low_u) / (high_u - low_u), (v - low_v) / (high_v - low_v))
                for u, v in projected
            ]
        for index, (p, n, (u, v)) in enumerate(zip(positions, normals, uv)):
            tangent = normal(subtract(tangent_direction, scale(n, dot(n, tangent_direction))))
            if mirror:
                u = 1 - u
                tangent = scale(tangent, -1)
            # Conversion reflects the coordinate basis. Preserve the bitangent orientation in glTF.
            tangent = (*gltf_vector(tangent), 1 if mirror else -1)
            uv_value = (u * uv_scale[0], v * uv_scale[1])
            joint_indices, joint_weights = ((joint, 0, 0, 0), (1, 0, 0, 0))
            if weights:
                joint_indices, joint_weights = weights[index]
            dense.append(
                (
                    gltf_vector(p),
                    gltf_vector(n),
                    (*uv_value,),
                    tangent,
                    joint_indices,
                    joint_weights,
                )
            )
        for index in range(1, len(positions) - 1):
            indices.extend((first, first + index + 1, first + index))

    def box(self, center, size, material, *, joint=0, uv_scale=(1, 1), mirror=False):
        x, y, z = center
        a, b, c = (dimension / 2 for dimension in size)
        points = [
            (x - a, y - b, z - c),
            (x + a, y - b, z - c),
            (x + a, y + b, z - c),
            (x - a, y + b, z - c),
            (x - a, y - b, z + c),
            (x + a, y - b, z + c),
            (x + a, y + b, z + c),
            (x - a, y + b, z + c),
        ]
        faces = [(3, 2, 1, 0), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
        for index, face in enumerate(faces):
            self.face(
                [points[corner] for corner in face],
                material,
                joint=joint,
                uv_scale=uv_scale,
                mirror=bool(index % 2) ^ mirror,
            )

    def cut_plate(self, center, size, bevel, material, *, joint=0, mirror=False):
        """Chamfer the YZ silhouette of an X-facing panel."""
        x, y, z = center
        a, b, c = (dimension / 2 for dimension in size)
        outline = [
            (-b + bevel, -c),
            (b - bevel, -c),
            (b, -c + bevel),
            (b, c - bevel),
            (b - bevel, c),
            (-b + bevel, c),
            (-b, c - bevel),
            (-b, -c + bevel),
        ]
        self.extrude_x(
            x - a, x + a, [(y + u, z + v) for u, v in outline], material, joint=joint, mirror=mirror
        )

    def extrude_x(self, start, end, yz, material, *, joint=0, mirror=False):
        area = sum(y1 * z2 - y2 * z1 for (y1, z1), (y2, z2) in zip(yz, yz[1:] + yz[:1]))
        if area < 0:
            yz = yz[::-1]
        front = [(end, y, z) for y, z in yz]
        back = [(start, y, z) for y, z in yz]
        self.face(front, material, joint=joint, mirror=mirror)
        self.face(list(reversed(back)), material, joint=joint, mirror=not mirror)
        for i, current in enumerate(front):
            next_index = (i + 1) % len(front)
            self.face(
                [back[i], back[next_index], front[next_index], current], material, joint=joint
            )

    def tube(self, start, end, radius, material, *, last_radius=None, sides=16, joint=0, caps=True):
        axis = normal(subtract(end, start))
        reference = (0, 0, 1) if abs(axis[2]) < 0.9 else (0, 1, 0)
        x_axis = normal(cross(reference, axis))
        y_axis = cross(axis, x_axis)
        last_radius = radius if last_radius is None else last_radius
        scratch = []
        for index in range(sides):
            angle = index * math.tau / sides
            direction = add(scale(x_axis, math.cos(angle)), scale(y_axis, math.sin(angle)))
            scratch.append(
                (
                    add(start, scale(direction, radius)),
                    add(end, scale(direction, last_radius)),
                    direction,
                )
            )
        for index, (first, last, outward) in enumerate(scratch):
            finish, top, next_outward = scratch[(index + 1) % sides]
            rise = subtract(last, first)
            surface_normal = normal(
                subtract(outward, scale(axis, dot(rise, outward) / dot(rise, axis)))
            )
            next_normal = normal(
                subtract(next_outward, scale(axis, dot(rise, outward) / dot(rise, axis)))
            )
            self.face(
                [first, finish, top, last],
                material,
                joint=joint,
                normals=[surface_normal, next_normal, next_normal, surface_normal],
            )
        if caps:
            self.face([row[1] for row in scratch], material, joint=joint)
            self.face([row[0] for row in reversed(scratch)], material, joint=joint)

    def ring_x(self, x, center_y, center_z, major, minor, material, *, joint=0, sides=24, slices=8):
        def point(t, k):
            radial = (0, math.cos(t), math.sin(t))
            n = (math.sin(k), radial[1] * math.cos(k), radial[2] * math.cos(k))
            return add((x, center_y, center_z), add(scale(radial, major), scale(n, minor))), n

        for sector in range(sides):
            a = math.tau * sector / sides
            b = math.tau * (sector + 1) / sides
            for section in range(slices):
                c = math.tau * section / slices
                d = math.tau * (section + 1) / slices
                loop = [point(a, c), point(b, c), point(b, d), point(a, d)]
                self.face(
                    [entry[0] for entry in loop],
                    material,
                    joint=joint,
                    normals=[entry[1] for entry in loop],
                )

    def bounds(self):
        vertices = [position for dense, _ in self.primitives.values() for position, *_ in dense]
        ant = [(-p[2], p[0], p[1]) for p in vertices]
        low = tuple(round(min(component), 3) for component in zip(*ant))
        high = tuple(round(max(component), 3) for component in zip(*ant))
        return low, high


def door():
    mesh = Geometry("H-12 Pressure Door", "door")
    mesh.cut_plate((0, 0, 0), (0.16, 1.35, 2.45), 0.13, "steel")
    for face in (-1, 1):
        x = 0.095 * face
        for side in (-1, 1):
            mirror = side * face < 0
            mesh.cut_plate(
                (x, 0.34 * side, -0.23), (0.035, 0.57, 1.55), 0.14, "blue", mirror=mirror
            )
            mesh.cut_plate((x * 1.18, 0.42 * side, -0.65), (0.018, 0.23, 0.43), 0.06, "steel")
        mesh.cut_plate((x * 1.3, 0, 0.66), (0.022, 0.55, 0.42), 0.095, "graphite")
        mesh.cut_plate((x * 1.49, 0, 0.66), (0.018, 0.43, 0.26), 0.07, "glass")
        mesh.cut_plate((x * 1.26, 0, -1.01), (0.023, 1.10, 0.18), 0.055, "warning", mirror=face < 0)
        mesh.box((x * 1.5, 0.48, 0.18), (0.1, 0.12, 0.32), "graphite")
        mesh.tube((x * 1.84, 0.48, 0.04), (x * 1.84, 0.48, 0.32), 0.035, "orange", sides=12)
        for y in (-0.50, 0.50):
            for z in (-0.80, 0.99):
                mesh.tube((x, y, z), (x * 1.37, y, z), 0.035, "steel", sides=6)
    for z in (-0.83, 0.83):
        mesh.tube((0, -0.63, z - 0.14), (0, -0.63, z + 0.14), 0.092, "graphite")
    return mesh


def frame():
    mesh = Geometry("Pressure Door Frame", "frame")
    for y in (-0.81, 0.81):
        mesh.cut_plate((0, y, -0.12), (0.47, 0.23, 2.54), 0.065, "steel")
        mesh.cut_plate((0.22, y, -0.18), (0.08, 0.23, 2.18), 0.067, "blue")
        mesh.cut_plate((-0.22, y, -0.18), (0.08, 0.23, 2.18), 0.067, "blue", mirror=True)
        mesh.box((0, 0.87 if y > 0 else -0.87, -1.20), (0.62, 0.29, 0.20), "graphite")
    mesh.cut_plate((0, 0, 1.22), (0.45, 1.85, 0.35), 0.13, "steel")
    mesh.cut_plate((0.23, 0, 1.22), (0.09, 0.72, 0.25), 0.05, "graphite")
    for y in (-0.22, 0.0, 0.22):
        mesh.cut_plate((0.29, y, 1.22), (0.035, 0.12, 0.07), 0.02, "orange_lamp")
    for x in (-0.29, 0.29):
        mesh.cut_plate((x, 0.82, 0.30), (0.065, 0.17, 0.31), 0.04, "graphite")
        mesh.cut_plate((x * 1.16, 0.82, 0.34), (0.034, 0.095, 0.11), 0.023, "glass")
    return mesh


def wall():
    mesh = Geometry("Modular Passage Wall", "wall")
    mesh.box((0, 0, 0), (3.96, 0.14, 2.71), "steel", uv_scale=(2, 2))
    for side in (-1, 1):
        y = 0.108 * side
        for x in (-1.32, 0.0, 1.32):
            mesh.box((x, y, -0.19), (1.23, 0.12, 1.58), "blue", mirror=side < 0)
            mesh.box((x, y, 0.91), (1.2, 0.12, 0.40), "graphite")
            for grille in range(6):
                mesh.box((x - 0.43 + grille * 0.17, y * 1.65, 0.91), (0.10, 0.035, 0.24), "steel")
        mesh.box((0, y * 1.35, -1.12), (3.96, 0.09, 0.18), "graphite")
        mesh.box((0, y * 1.36, 0.55), (3.98, 0.07, 0.075), "orange")
        mesh.box((0, y * 1.35, 1.28), (3.98, 0.07, 0.09), "graphite")
    for x in (-1.96, 1.96):
        mesh.box((x, 0, 0), (0.09, 0.40, 2.74), "steel")
    return mesh


def rib():
    mesh = Geometry("Passage Reinforcement Rib", "rib")
    outline = [
        (-0.18, -1.365),
        (0.18, -1.365),
        (0.22, -1.205),
        (0.13, -0.89),
        (0.13, 0.79),
        (0.22, 1.11),
        (0.20, 1.365),
        (-0.20, 1.365),
        (-0.22, 1.11),
        (-0.13, 0.79),
        (-0.13, -0.89),
        (-0.22, -1.205),
    ]
    # Split the concave silhouette into convex sections for the primitive fan.
    for polygon in (outline[:4] + outline[10:], [outline[i] for i in (3, 4, 9, 10)], outline[4:10]):
        area = sum(
            y1 * z2 - y2 * z1 for (y1, z1), (y2, z2) in zip(polygon, polygon[1:] + polygon[:1])
        )
        mesh.extrude_x(-0.14, 0.14, polygon if area > 0 else polygon[::-1], "steel")
    for z in (-0.88, 0.88):
        mesh.cut_plate((0.155, 0, z), (0.06, 0.30, 0.28), 0.05, "graphite")
        mesh.cut_plate((0.195, 0, z), (0.029, 0.16, 0.075), 0.015, "glass")
    return mesh


def cabinet():
    mesh = Geometry("Coolant Control Cabinet", "cabinet")
    mesh.cut_plate((0, 0, 0), (0.70, 1.12, 1.89), 0.09, "blue")
    for y in (-0.40, 0.40):
        mesh.box((0, y, -0.89), (0.76, 0.20, 0.17), "graphite")
    mesh.cut_plate((0.365, 0, 0.29), (0.09, 0.99, 0.96), 0.11, "steel")
    mesh.cut_plate((0.427, -0.09, 0.50), (0.065, 0.66, 0.37), 0.07, "graphite")
    mesh.cut_plate((0.467, -0.09, 0.50), (0.03, 0.49, 0.23), 0.042, "glass")
    for line in range(3):
        mesh.box(
            (0.486, -0.20 + line * 0.07, 0.49), (0.01, 0.032, 0.12 - 0.025 * line), "cyan_lamp"
        )
    for z in (0.49, 0.29, 0.09):
        mesh.tube((0.413, 0.33, z), (0.465, 0.33, z), 0.056, "graphite", sides=12)
        mesh.tube((0.465, 0.33, z), (0.48, 0.33, z), 0.039, "orange_lamp", sides=12)
    mesh.cut_plate((0.362, 0, -0.52), (0.07, 0.92, 0.42), 0.065, "graphite")
    for z in (-0.65, -0.55, -0.45, -0.35):
        mesh.box((0.418, 0.025, z), (0.035, 0.76, 0.04), "steel")
    return mesh


def bench():
    mesh = Geometry("Instrument Workbench", "bench")
    mesh.cut_plate((0, 0, 0.30), (0.72, 1.60, 0.11), 0.04, "steel")
    mesh.box((0.02, 0, 0.25), (0.73, 1.60, 0.10), "blue")
    mesh.box((0.11, -0.30, 0.362), (0.38, 0.72, 0.026), "graphite")
    for y in (-0.65, 0.65):
        for x in (-0.21, 0.21):
            mesh.cut_plate((x, y, -0.14), (0.16, 0.16, 0.65), 0.043, "steel")
            mesh.box((x, y, -0.451), (0.24, 0.24, 0.08), "graphite")
        mesh.box((0, y, -0.26), (0.61, 0.125, 0.08), "orange")
    mesh.box((0, 0, -0.31), (0.59, 1.39, 0.065), "blue")
    mesh.cut_plate((-0.02, 0.49, 0.10), (0.62, 0.40, 0.22), 0.05, "blue")
    mesh.cut_plate((0.308, 0.49, 0.10), (0.064, 0.35, 0.16), 0.027, "steel")
    mesh.box((0.356, 0.49, 0.11), (0.047, 0.20, 0.045), "graphite")
    return mesh


def brace():
    mesh = Geometry("Triangular Machinery Brace", "brace")
    # Three gusset bars describe the triangular silhouette and leave the center open.
    mesh.extrude_x(
        -0.12, 0.12, [(-0.38, -0.44), (0.37, -0.44), (0.37, -0.29), (-0.38, -0.29)], "steel"
    )
    mesh.extrude_x(
        -0.12, 0.12, [(-0.38, -0.30), (-0.23, -0.30), (-0.23, 0.43), (-0.38, 0.43)], "steel"
    )
    mesh.extrude_x(
        -0.10, 0.10, [(-0.24, 0.42), (0.41, -0.30), (0.24, -0.32), (-0.31, 0.32)], "orange"
    )
    mesh.box((0, 0, -0.50), (0.55, 0.93, 0.12), "graphite")
    for y, z in ((-0.30, 0.32), (-0.30, -0.36), (0.29, -0.36)):
        mesh.tube((0.11, y, z), (0.161, y, z), 0.061, "graphite", sides=6)
    return mesh


def turbine():
    mesh = Geometry("Axial Extraction Turbine", "turbine")
    mesh.tube((-0.78, 0, 0), (-0.45, 0, 0), 0.43, "steel", last_radius=0.59, sides=32)
    mesh.tube((-0.45, 0, 0), (0.55, 0, 0), 0.59, "blue", sides=32, caps=False)
    mesh.tube((0.58, 0, 0), (0.64, 0, 0), 0.55, "graphite", sides=32)
    mesh.ring_x(0.64, 0, 0, 0.55, 0.105, "steel", sides=32)
    mesh.ring_x(-0.45, 0, 0, 0.56, 0.075, "steel")
    mesh.tube((0.635, 0, 0), (0.735, 0, 0), 0.151, "steel", sides=16)
    mesh.tube((0.735, 0, 0), (0.883, 0, 0), 0.13, "orange", last_radius=0.065, sides=16)
    for index in range(9):
        angle = index * math.tau / 9
        blade = []
        for length, shift in (
            (0.12, -0.14),
            (0.48, -0.28),
            (0.53, -0.10),
            (0.44, 0.08),
            (0.13, 0.35),
        ):
            blade.append((math.cos(angle + shift) * length, math.sin(angle + shift) * length))
        area = sum(y1 * z2 - y2 * z1 for (y1, z1), (y2, z2) in zip(blade, blade[1:] + blade[:1]))
        mesh.extrude_x(
            0.64, 0.687, blade if area > 0 else blade[::-1], "steel", mirror=bool(index % 2)
        )
    for y in (-0.35, 0.35):
        mesh.box((-0.04, y, -0.58), (1.1, 0.20, 0.29), "graphite")
        mesh.box((-0.04, y, -0.70), (1.25, 0.29, 0.10), "steel")
    mesh.cut_plate((0.08, 0, 0.64), (0.57, 0.39, 0.20), 0.06, "graphite")
    mesh.box((0.05, 0.03, 0.75), (0.35, 0.17, 0.035), "orange_lamp")
    return mesh


def pipe():
    mesh = Geometry("Flanged Coolant Pipe Segment", "pipe")
    mesh.tube((-1.43, 0, 0), (1.43, 0, 0), 0.125, "steel", sides=24)
    for x in (-1.43, -0.77, 0.77, 1.43):
        mesh.ring_x(x, 0, 0, 0.132, 0.045, "graphite", sides=16)
    for x in (-0.95, 0.95):
        mesh.tube((x - 0.14, 0, 0), (x + 0.14, 0, 0), 0.128, "warning", sides=20)
    for x in (-1.44, 1.44):
        for index in range(6):
            phase = index * math.tau / 6
            y, z = 0.146 * math.cos(phase), 0.146 * math.sin(phase)
            mesh.tube((x - 0.06, y, z), (x + 0.06, y, z), 0.029, "steel", sides=6)
    return mesh


def battery():
    mesh = Geometry("Lumen Cell Battery", "battery")
    mesh.cut_plate((0, 0, -0.02), (0.37, 0.32, 0.32), 0.075, "graphite")
    mesh.cut_plate((0, 0, -0.04), (0.42, 0.35, 0.20), 0.041, "orange")
    for x in (-0.22, 0.22):
        mesh.cut_plate((x, 0, -0.008), (0.045, 0.27, 0.25), 0.065, "steel", mirror=x < 0)
        mesh.cut_plate((x * 1.15, 0, -0.013), (0.035, 0.17, 0.09), 0.025, "cyan_lamp", mirror=x < 0)
    for y in (-0.108, 0.108):
        mesh.tube((-0.12, y, 0.14), (-0.12, y, 0.177), 0.042, "steel", sides=10)
        mesh.tube((0.12, y, 0.14), (0.12, y, 0.177), 0.042, "steel", sides=10)
        mesh.tube((-0.12, y, 0.178), (0.12, y, 0.178), 0.027, "graphite", sides=10)
    for index in range(5):
        mesh.box((0.031 + index * 0.028, -0.181, -0.047), (0.01, 0.016, 0.09), "cyan_lamp")
    return mesh


def deck():
    mesh = Geometry("Ribbed Service Deck", "deck")
    mesh.box((0, 0, -0.035), (4.0, 2.0, 0.13), "graphite", uv_scale=(2, 1))
    for x in (-0.992, 0.992):
        mesh.box((x, 0, 0.027), (1.965, 1.955, 0.142), "steel", uv_scale=(2, 2), mirror=x < 0)
    for y in (-0.967, 0.967):
        mesh.box((0, y, 0.085), (3.986, 0.058, 0.030), "graphite", uv_scale=(4, 1))
    for x in (-1.90, -0.105, 0.105, 1.90):
        for y in (-0.846, 0.846):
            mesh.tube((x, y, 0.097), (x, y, 0.100), 0.023, "graphite", sides=8)
    return mesh


def beacon():
    mesh = Geometry("Floor-mounted Status Beacon", "beacon")
    mesh.cut_plate((0, 0, 0.59), (0.275, 0.37, 1.05), 0.075, "steel")
    mesh.box((0, 0, 0.05), (0.32, 0.43, 0.10), "graphite")
    mesh.cut_plate((0.13, 0, 0.84), (0.13, 0.34, 0.40), 0.075, "graphite")
    mesh.cut_plate((0.205, 0, 0.9), (0.040, 0.238, 0.18), 0.037, "glass")
    mesh.cut_plate((0.211, 0, 0.748), (0.026, 0.174, 0.053), 0.022, "cyan_lamp")
    mesh.cut_plate((0.14, 0, 0.28), (0.037, 0.269, 0.285), 0.064, "warning")
    return mesh


def technician():
    mesh = Geometry("T-07 Mobile Repair Technician", "technician", skinned=True)
    # Joint records are (name, parent, local translation). Source vertices use the
    # same model origin as the rest skeleton, which is at the robot's feet.
    joints = [
        ("hip", None, (0, 0, 0.74)),
        ("torso", 0, (0, 0, 0.22)),
        ("head", 1, (0.01, 0, 0.33)),
        ("upper_arm_l", 1, (0, -0.26, 0.20)),
        ("forearm_l", 3, (0.015, -0.09, -0.23)),
        ("upper_arm_r", 1, (0, 0.26, 0.20)),
        ("forearm_r", 5, (-0.02, 0.09, -0.23)),
        ("thigh_l", 0, (0, -0.125, -0.055)),
        ("shin_l", 7, (0.015, 0, -0.29)),
        ("thigh_r", 0, (0, 0.125, -0.055)),
        ("shin_r", 9, (0.015, 0, -0.29)),
    ]
    mesh.cut_plate((0, 0, 0.765), (0.32, 0.39, 0.22), 0.058, "graphite", joint=0)
    mesh.cut_plate((0.10, 0, 0.76), (0.18, 0.33, 0.18), 0.05, "orange", joint=0)
    mesh.tube((0, 0, 0.79), (0, 0, 1.055), 0.135, "graphite", joint=1)
    mesh.cut_plate((0, 0, 1.033), (0.35, 0.44, 0.37), 0.09, "orange", joint=1)
    mesh.cut_plate((0.187, 0, 1.047), (0.08, 0.32, 0.25), 0.065, "steel", joint=1)
    mesh.cut_plate((0.237, 0, 1.10), (0.035, 0.21, 0.079), 0.023, "glass", joint=1)
    for line in (-0.078, -0.026, 0.026, 0.078):
        mesh.box((0.228, line, 0.988), (0.025, 0.025, 0.057), "graphite", joint=1)
    mesh.cut_plate((-0.202, 0, 1.027), (0.16, 0.34, 0.34), 0.068, "steel", joint=1)
    for y in (-0.13, 0.13):
        mesh.tube((-0.293, y, 0.9), (-0.293, y, 1.17), 0.045, "graphite", joint=1, sides=12)
    mesh.tube((0.012, 0, 1.206), (0.012, 0, 1.326), 0.088, "graphite", joint=2)
    mesh.cut_plate((0.032, 0, 1.393), (0.307, 0.333, 0.215), 0.066, "orange", joint=2)
    mesh.cut_plate((0.188, 0, 1.395), (0.065, 0.294, 0.128), 0.052, "graphite", joint=2)
    mesh.cut_plate((0.225, 0, 1.394), (0.026, 0.243, 0.078), 0.033, "cyan_lamp", joint=2)
    for y in (-0.167, 0.167):
        mesh.tube((0, y, 1.401), (0, y * 1.16, 1.401), 0.057, "steel", joint=2, sides=12)
    mesh.tube((-0.089, 0.080, 1.474), (-0.119, 0.092, 1.585), 0.014, "graphite", joint=2, sides=8)
    mesh.tube(
        (-0.119, 0.092, 1.584), (-0.126, 0.092, 1.608), 0.025, "orange_lamp", joint=2, sides=10
    )

    for side, upper, lower, thigh, shin in ((-1, 3, 4, 7, 8), (1, 5, 6, 9, 10)):
        mesh.tube((0, 0.22 * side, 1.16), (0, 0.315 * side, 1.16), 0.100, "graphite", joint=upper)
        mesh.cut_plate(
            (0.013, 0.302 * side, 1.119), (0.22, 0.167, 0.20), 0.034, "orange", joint=upper
        )
        mesh.tube((0, 0.31 * side, 1.098), (0.009, 0.35 * side, 0.92), 0.069, "steel", joint=upper)
        mesh.tube(
            (0.014, 0.31 * side, 0.93), (0.014, 0.39 * side, 0.93), 0.068, "graphite", joint=lower
        )
        mesh.cut_plate(
            (0.005, 0.365 * side, 0.825),
            (0.177, 0.139, 0.207),
            0.04,
            "steel" if side < 0 else "orange",
            joint=lower,
            mirror=side < 0,
        )
        if side > 0:
            # External wrench head makes the two arms visibly distinct.
            mesh.tube(
                (0.009, 0.365, 0.75), (0.009, 0.365, 0.68), 0.052, "graphite", joint=lower, sides=12
            )
            for x in (-0.052, 0.075):
                mesh.tube((x, 0.365, 0.708), (x, 0.365, 0.608), 0.03, "steel", joint=lower, sides=8)
        else:
            mesh.cut_plate(
                (0.012, -0.366, 0.707), (0.16, 0.119, 0.11), 0.026, "graphite", joint=lower
            )
            mesh.cut_plate(
                (0.099, -0.366, 0.712), (0.024, 0.072, 0.036), 0.012, "glass", joint=lower
            )

        y = side * 0.125
        mesh.tube((0, y, 0.68), (0.015, y, 0.39), 0.091, "graphite", joint=thigh)
        mesh.cut_plate((0.022, y, 0.563), (0.219, 0.180, 0.197), 0.045, "orange", joint=thigh)
        mesh.tube(
            (0.014, y - 0.079, 0.393), (0.014, y + 0.079, 0.393), 0.086, "graphite", joint=shin
        )
        mesh.cut_plate(
            (0.045, y, 0.244), (0.213, 0.17, 0.278), 0.053, "steel", joint=shin, mirror=side > 0
        )
        mesh.cut_plate((0.168, y, 0.305), (0.048, 0.12, 0.115), 0.025, "orange", joint=shin)
        mesh.cut_plate((0.070, y, 0.074), (0.315, 0.183, 0.13), 0.025, "graphite", joint=shin)
        mesh.cut_plate((0.14, y, 0.103), (0.209, 0.145, 0.088), 0.025, "orange", joint=shin)
        mesh.box((0.067, y, 0.0175), (0.329, 0.189, 0.035), "graphite", joint=shin)

    x_axis, y_axis, z_axis = (1, 0, 0), (0, 1, 0), (0, 0, 1)

    def turns(joint, axis, angles):
        return joint, "rotation", [gltf_quaternion(axis, math.radians(angle)) for angle in angles]

    clips = [
        (
            "Idle",
            (0.0, 0.5, 1.0, 1.5, 2.0),
            [
                (
                    0,
                    "translation",
                    [gltf_vector((0, 0, z)) for z in (0.74, 0.752, 0.744, 0.75, 0.74)],
                ),
                turns(1, x_axis, (0, 2, 0, -2, 0)),
                turns(2, z_axis, (-8, 0, 12, 2, -8)),
                turns(3, y_axis, (3, 8, 3, 0, 3)),
                turns(5, y_axis, (-4, 0, 2, 0, -4)),
                turns(4, y_axis, (-9, -13, -9, -8, -9)),
                turns(6, y_axis, (-12, -15, -12, -9, -12)),
            ],
        ),
        (
            "Service Walk",
            (0.0, 0.3, 0.6, 0.9, 1.2),
            [
                (
                    0,
                    "translation",
                    [gltf_vector((0, 0, z)) for z in (0.744, 0.772, 0.744, 0.772, 0.744)],
                ),
                turns(1, z_axis, (-9, 0, 9, 0, -9)),
                turns(2, z_axis, (4, 2, -4, -2, 4)),
                turns(3, y_axis, (-26, -8, 14, -8, -26)),
                turns(5, y_axis, (14, -8, -26, -8, 14)),
                turns(4, y_axis, (-15, -24, -36, -24, -15)),
                turns(6, y_axis, (-36, -23, -15, -23, -36)),
                turns(7, y_axis, (24, 5, -21, 0, 24)),
                turns(9, y_axis, (-21, 0, 24, 5, -21)),
                turns(8, y_axis, (-5, -27, -12, -4, -5)),
                turns(10, y_axis, (-12, -4, -5, -27, -12)),
            ],
        ),
    ]
    return mesh, joints, clips


def materials():
    tex = lambda index: {"index": index}

    def finish(name, asset_id, color, metallic, roughness, *, texture=None, emissive=None):
        pbr = {
            "baseColorFactor": [*color, 1],
            "metallicFactor": metallic,
            "roughnessFactor": roughness,
            "metallicRoughnessTexture": tex(3),
        }
        if texture is not None:
            pbr["baseColorTexture"] = tex(texture)
        material = {
            "name": name,
            "extras": {"antId": asset_id},
            "pbrMetallicRoughness": pbr,
            "normalTexture": {"index": 2, "scale": 0.55},
            "occlusionTexture": tex(3),
        }
        if emissive:
            material["emissiveFactor"] = emissive
        return material

    return {
        "steel": finish(
            "Brushed Chromium Steel", "steel", (0.49, 0.56, 0.61), 0.80, 0.64, texture=0
        ),
        "blue": finish("Petrol Ceramic Paint", "blue", (0.088, 0.229, 0.28), 0.40, 0.68, texture=0),
        "graphite": finish(
            "Graphite Polyurethane", "graphite", (0.041, 0.047, 0.049), 0.11, 0.95, texture=0
        ),
        "warning": finish("Hazard Stripe", "warning", (0.93, 0.95, 0.97), 0.16, 0.72, texture=1),
        "orange": finish(
            "Rescue Amber Enamel", "orange", (0.80, 0.31, 0.05), 0.44, 0.61, texture=0
        ),
        "glass": finish(
            "Blue Instrument Glass",
            "glass",
            (0.022, 0.23, 0.26),
            0.30,
            0.32,
            emissive=(0.01, 0.14, 0.16),
        ),
        "cyan_lamp": finish(
            "Cyan Status Emitter",
            "cyan_lamp",
            (0.025, 0.68, 0.70),
            0.12,
            0.52,
            emissive=(0.11, 0.83, 0.92),
        ),
        "orange_lamp": finish(
            "Amber Status Emitter",
            "orange_lamp",
            (0.89, 0.36, 0.02),
            0.1,
            0.55,
            emissive=(0.90, 0.30, 0.005),
        ),
    }


class SourceDocument:
    def __init__(self):
        finish = materials()
        self.material_ids = {name: index for index, name in enumerate(finish)}
        self.data = bytearray()
        self.json = {
            "asset": {"version": "2.0", "generator": "Repair Station SourceArt"},
            "scene": 0,
            "scenes": [{"name": "Repair Station Source Art", "nodes": []}],
            "nodes": [],
            "buffers": [],
            "bufferViews": [],
            "accessors": [],
            "meshes": [],
            "materials": list(finish.values()),
            "images": [
                {"name": name, "uri": path, "extras": {"antId": asset_id}}
                for name, path, asset_id in (
                    ("Mill Brushed Paint", "StationPaint.png", "station_paint"),
                    ("Painted Warning Stripe", "StationWarning.png", "station_warning"),
                    ("Surface Micro-Normal", "StationNormal.png", "station_normal"),
                    ("Occlusion Roughness Metal", "StationOrm.png", "station_orm"),
                )
            ],
            "textures": [{"source": i, "sampler": 0} for i in range(4)],
            "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}],
        }

    def accessor(self, rows, component, shape, *, target=None, bounds=False):
        specifier = {5121: "B", 5123: "H", 5125: "I", 5126: "f"}[component]
        self.data.extend(b"\x00" * ((-len(self.data)) % 4))
        offset = len(self.data)
        for row in rows:
            self.data.extend(struct.pack("<" + specifier * len(row), *row))
        view = {"buffer": 0, "byteOffset": offset, "byteLength": len(self.data) - offset}
        if target:
            view["target"] = target
        accessor = {
            "bufferView": len(self.json["bufferViews"]),
            "componentType": component,
            "count": len(rows),
            "type": shape,
        }
        self.json["bufferViews"].append(view)
        if bounds:
            accessor["min"] = [min(axis) for axis in zip(*rows)]
            accessor["max"] = [max(axis) for axis in zip(*rows)]
        self.json["accessors"].append(accessor)
        return len(self.json["accessors"]) - 1

    def mesh(self, source):
        primitives = []
        for material, (vertices, indices) in source.primitives.items():
            positions, normals, uvs, tangents, joints, weights = [
                list(rows) for rows in zip(*vertices)
            ]
            attributes = {
                "POSITION": self.accessor(positions, 5126, "VEC3", target=34962, bounds=True),
                "NORMAL": self.accessor(normals, 5126, "VEC3", target=34962),
                "TEXCOORD_0": self.accessor(uvs, 5126, "VEC2", target=34962),
                "TANGENT": self.accessor(tangents, 5126, "VEC4", target=34962),
            }
            if source.skinned:
                attributes["JOINTS_0"] = self.accessor(joints, 5121, "VEC4", target=34962)
                attributes["WEIGHTS_0"] = self.accessor(weights, 5126, "VEC4", target=34962)
            primitive = {
                "attributes": attributes,
                "material": self.material_ids[material],
                "indices": self.accessor([(i,) for i in indices], 5123, "SCALAR", target=34963),
            }
            primitives.append(primitive)
        identifier = {"antId": source.asset_id}
        index = len(self.json["nodes"])
        self.json["scenes"][0]["nodes"].append(index)
        self.json["nodes"].append(
            {"name": source.name, "extras": identifier, "mesh": len(self.json["meshes"])}
        )
        self.json["meshes"].append({"name": source.name, "primitives": primitives})
        low, high = source.bounds()
        print(f"mesh:{source.asset_id:11s}  min {low}  max {high}  sections {len(primitives)}")
        return index

    def skin(self, mesh_node, joints, clips):
        first_bone = len(self.json["nodes"])
        global_rest = []
        inverse_bind = []
        for name, parent, local in joints:
            local = gltf_vector(local)
            world = local if parent is None else add(local, global_rest[parent])
            global_rest.append(world)
            node_index = len(self.json["nodes"])
            self.json["nodes"].append({"name": name, "translation": local})
            if parent is None:
                self.json["scenes"][0]["nodes"].append(node_index)
            else:
                self.json["nodes"][parent + first_bone].setdefault("children", []).append(
                    node_index
                )
            x, y, z = world
            inverse_bind.append((1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -x, -y, -z, 1))
        self.json["skins"] = [
            {
                "name": "T-07 Kinematic Assembly",
                "skeleton": first_bone,
                "joints": list(range(first_bone, first_bone + len(joints))),
                "inverseBindMatrices": self.accessor(inverse_bind, 5126, "MAT4"),
            }
        ]
        self.json["nodes"][mesh_node]["skin"] = 0
        self.json["animations"] = []
        for name, seconds, tracks in clips:
            clip = {"name": name, "samplers": [], "channels": []}
            times = self.accessor([(value,) for value in seconds], 5126, "SCALAR", bounds=True)
            for joint, path, values in tracks:
                output = self.accessor(values, 5126, "VEC4" if path == "rotation" else "VEC3")
                target = {"node": first_bone + joint, "path": path}
                clip["channels"].append({"sampler": len(clip["samplers"]), "target": target})
                clip["samplers"].append(
                    {"input": times, "output": output, "interpolation": "LINEAR"}
                )
            self.json["animations"].append(clip)

    def prune_unused_materials(self):
        """Keep all JSON arrays in the editable source self-consistent."""
        used = sorted(
            {
                primitive["material"]
                for mesh in self.json["meshes"]
                for primitive in mesh["primitives"]
            }
        )
        compact = {original: new for new, original in enumerate(used)}
        self.json["materials"] = [self.json["materials"][index] for index in used]
        for mesh in self.json["meshes"]:
            for primitive in mesh["primitives"]:
                primitive["material"] = compact[primitive["material"]]

    def write(self, name, binary):
        self.prune_unused_materials()
        if not binary:
            uri = name + ".bin"
            (OUTPUT / uri).write_bytes(self.data)
            self.json["buffers"] = [{"byteLength": len(self.data), "uri": uri}]
            (OUTPUT / (name + ".gltf")).write_text(
                json.dumps(self.json, indent=2) + "\n", encoding="utf-8", newline="\n"
            )
            return
        self.json["buffers"] = [{"byteLength": len(self.data)}]
        document = json.dumps(self.json, separators=(",", ":")).encode()
        document += b" " * ((-len(document)) % 4)
        binary_data = self.data + b"\x00" * ((-len(self.data)) % 4)
        header = struct.pack("<4sII", b"glTF", 2, 28 + len(document) + len(binary_data))
        glb = header + struct.pack("<I4s", len(document), b"JSON") + document
        glb += struct.pack("<I4s", len(binary_data), b"BIN\x00") + binary_data
        (OUTPUT / (name + ".glb")).write_bytes(glb)


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    write_png("StationPaint.png", 128, 128, paint)
    write_png("StationWarning.png", 128, 64, warning)
    write_png("StationNormal.png", 128, 128, tread_normal)
    write_png("StationOrm.png", 128, 128, orm)
    write_png("StationEnvironment.png", ENVIRONMENT_WIDTH, ENVIRONMENT_HEIGHT, station_environment)
    station = SourceDocument()
    for build in (
        door,
        frame,
        wall,
        rib,
        cabinet,
        bench,
        brace,
        turbine,
        pipe,
        battery,
        deck,
        beacon,
    ):
        station.mesh(build())
    station.write("StationKit", binary=False)
    robot = SourceDocument()
    model, joints, clips = technician()
    robot.skin(robot.mesh(model), joints, clips)
    robot.write("Technician", binary=True)


if __name__ == "__main__":
    main()
