"""Build and export the three original Alder Creek residents in Blender 5.3."""

import argparse
from collections import defaultdict
import json
import math
from pathlib import Path
import random
import sys

import bpy
import numpy as np
from mathutils import Quaternion, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.dont_write_bytecode = True
from PeopleMesh import (HumanSource, Proxy, Surface, average, bind_skin, load_texture, make_object,
                        make_rig, material, select, subgroup, tube_mesh, world_point)
from PeoplePose import CLIPS, author_actions, pose_character, reset_pose
from ExportPerson import export_person
from NoraWardrobe import chest_badge, fitted_shirt
from PeopleSurface import author_detail


PEOPLE = {
    "Nora": {
        "height": 1.68, "age": 31, "role": "Coffee shop owner", "clip": "ServeTray",
        "skin": ("young_african_female", "young_darkskinned_female_diffuse.png"),
        "eyes": "brown", "brows": "eyebrow006", "lashes": "eyelashes03", "hair": "afro01",
        "tone": (0.51, 0.74, 0.67), "seam": (0.17, 0.31, 0.27),
        "targets": {"macrodetails/african-female-young": 0.74, "macrodetails/caucasian-female-young": 0.26,
                    "macrodetails/universal-female-young-maxmuscle-averageweight": 0.44,
                    "head/head-oval": 0.20, "mouth/mouth-angles-up": 0.20, "nose/nose-scale-horiz-decr": 0.23,
                    "mouth/mouth-lowerlip-volume-incr": 0.20, "chin/chin-width-incr": 0.21,
                    "cheek/l-cheek-bones-incr": 0.29, "cheek/r-cheek-bones-incr": 0.30,
                    "eyes/l-eye-height2-decr": 0.62, "eyes/r-eye-height2-decr": 0.63,
                    "eyes/l-eye-height3-decr": 0.37, "eyes/r-eye-height3-decr": 0.36,
                    "eyes/l-eye-eyefold-down": 0.25, "eyes/r-eye-eyefold-down": 0.24},
    },
    "June": {
        "height": 1.64, "age": 28, "role": "Photographer", "clip": "FramePhotograph",
        "skin": ("young_asian_female", "young_lightskinned_female_diffuse3.png"),
        "eyes": "brown", "brows": "eyebrow004", "lashes": "eyelashes02", "hair": "short04",
        "tone": (0.179, 0.239, 0.127), "seam": (0.090, 0.123, 0.057),
        "targets": {"macrodetails/asian-female-young": 0.90, "macrodetails/caucasian-female-young": 0.10,
                    "macrodetails/universal-female-young-averagemuscle-minweight": 0.37,
                    "macrodetails/universal-female-young-maxmuscle-averageweight": 0.23,
                    "head/head-invertedtriangular": 0.33, "head/head-scale-vert-decr": 0.14,
                    "chin/chin-width-decr": 0.28, "nose/nose-scale-vert-decr": 0.20,
                    "mouth/mouth-lowerlip-height-decr": 0.11},
    },
    "Tess": {
        "height": 1.77, "age": 36, "role": "Cinema manager", "clip": "Welcome",
        "skin": ("middleage_caucasian_female", "middleage_lightskinned_female_diffuse.png"),
        "eyes": "green", "brows": "eyebrow002", "lashes": "eyelashes04", "hair": "long01",
        "tone": (0.335, 0.096, 0.118), "seam": (0.161, 0.034, 0.045),
        "targets": {"macrodetails/caucasian-female-young": 0.84, "macrodetails/caucasian-female-old": 0.16,
                    "head/head-diamond": 0.33, "head/head-scale-vert-incr": 0.21, "nose/nose-scale-vert-incr": 0.25,
                    "nose/nose-hump-incr": 0.17, "cheek/l-cheek-bones-incr": 0.37,
                    "cheek/r-cheek-bones-incr": 0.36, "mouth/mouth-angles-up": 0.27},
    },
}


def alpha_mask(mat, threshold):
    nodes = mat.node_tree.nodes
    image = next(node for node in nodes if node.type == "TEX_IMAGE")
    threshold_node = nodes.new("ShaderNodeMath")
    threshold_node.operation = "GREATER_THAN"
    threshold_node.inputs[1].default_value = threshold
    threshold_node.location = (-230, 280)
    mat.node_tree.links.new(image.outputs["Alpha"], threshold_node.inputs[0])
    mat.node_tree.links.new(threshold_node.outputs[0], nodes.get("Principled BSDF").inputs["Alpha"])
    mat.use_backface_culling = False


def tint_image_material(mat, rgb):
    nodes = mat.node_tree.nodes
    links = mat.node_tree.links
    shader = nodes.get("Principled BSDF")
    image = shader.inputs["Base Color"].links[0].from_socket
    mix = nodes.new("ShaderNodeMix")
    mix.data_type = "RGBA"
    mix.blend_type = "MULTIPLY"
    mix.inputs[0].default_value = 1.0
    links.new(image, mix.inputs[6])
    mix.inputs[7].default_value = (*rgb, 1.0)
    links.new(mix.outputs[2], shader.inputs["Base Color"])


def cloth_texture(name, tone, work, seed):
    width = 384
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:width, 0:width]
    tiny_weave = 0.031 * np.sin(x * math.pi * 0.72) * np.cos(y * math.pi * 0.57)
    if name == "Nora fabric":
        # Fine workwear ribs follow the grain without reading as broad stripes in the engine.
        tiny_weave += 0.023 * np.sin(x * math.pi * 0.215)
    variation = 1 + tiny_weave + 0.034 * np.sin((x + y) * 0.113) + rng.normal(0, 0.019, (width, width))
    linear = np.clip(variation[:, :, None] * np.array(tone)[None, None, :], 0.0, 1.0)
    colors = np.concatenate((linear, np.ones((width, width, 1))), axis=-1).astype(np.float32)
    image = bpy.data.images.new(name, width=width, height=width, alpha=False)
    image.colorspace_settings.name = "sRGB"
    image.pixels.foreach_set(np.clip(colors, 0, 1).reshape(-1))
    image.filepath_raw = str(work / (name.replace(" ", "-") + ".png"))
    image.file_format = "PNG"
    image.save()
    image.pack()
    return image


def eye_tone(source, name, work):
    """Change the CC0 iris swatches while retaining their vein and pupil texture."""
    width, height = source.size
    texels = np.empty(width * height * 4, dtype=np.float32)
    source.pixels.foreach_get(texels)
    texels = texels.reshape((height, width, 4))
    rows, cols = np.ogrid[:height, :width]
    influence = np.zeros((height, width), dtype=np.float32)
    for u, v in ((0.293, 0.298), (0.706, 0.704)):
        distance = ((cols / width - u)**2 + (rows / height - v)**2)**0.5
        influence = np.maximum(influence, np.clip((0.117 - distance) / 0.011, 0.0, 1.0))
    colors = texels[:, :, :3].copy()
    luminance = colors[:, :, 0] * 0.31 + colors[:, :, 1] * 0.54 + colors[:, :, 2] * 0.15
    tone = np.array({"Nora": (1.03, 0.82, 0.62), "June": (0.94, 0.81, 0.67), "Tess": (0.78, 0.97, 0.75)}[name])
    texels[:, :, :3] = colors * (1 - influence[:, :, None]) + (luminance[:, :, None] * tone) * influence[:, :, None]
    image = bpy.data.images.new(name + " iris calibrated", width=width, height=height, alpha=True)
    image.colorspace_settings.name = "sRGB"
    image.pixels.foreach_set(np.clip(texels, 0, 1).reshape(-1))
    image.filepath_raw = str(work / (name + "-iris.png"))
    image.file_format = "PNG"
    image.save()
    image.pack()
    return image


class Resident:
    def __init__(self, name, human, assets, work, export):
        self.name = name
        self.spec = PEOPLE[name]
        self.tag = "alder-creek.people." + name.lower()
        self.source, self.assets, self.work, self.export = human, assets, work, export
        self.shape = human.shape(self.spec["targets"])
        body = human.body.groups["body"]
        ground = min(self.shape[i].y for i in body)
        maximum = max(self.shape[i].y for i in body)
        self.shoe_name = {"Nora": "shoes01", "June": "shoes03", "Tess": "shoes02"}[name]
        shoe = self.proxy("clothes", self.shoe_name)
        shoe_points, _ = shoe.fit(self.shape, ground, 1.0, human.weights)
        self.ground = ground + min(point.z for point in shoe_points)
        self.factor = self.spec["height"] / (maximum - self.ground)
        self.world = [world_point(point, self.ground, self.factor) for point in self.shape]
        self.rig = make_rig(name, self.tag, export, human, self.shape, self.ground, self.factor)
        self.parts = []
        self.mask = set()

    def mat(self, nickname, color, roughness, metal=0.0, image=None, normal=None):
        return material(nickname, self.tag + ".material." + nickname.lower().replace(" ", "-"),
                        color, roughness, metal, image, normal)

    def proxy(self, category, name):
        return Proxy(self.assets / category / name)

    def build_proxy(self, proxy, name, material, islands=None, offset=None, pinned=None, filter_face=None):
        vertices, weights = proxy.fit(self.shape, self.ground, self.factor, self.source.weights)
        faces = proxy.mesh.faces
        if islands is not None:
            faces = [face for face in faces if face[1][0] in islands]
        if filter_face:
            faces = [face for face in faces if all(filter_face(vertices[i]) for i in face[1])]
        ids, points, polygons, uvs = subgroup(proxy.mesh, vertices, faces)
        if offset:
            points = [offset(point) for point in points]
        obj = make_object(name, self.tag + "." + name.lower().replace(" ", "-"), self.export,
                          points, polygons, uvs, [material])
        bind_skin(obj, self.rig, [{pinned: 1.0} if pinned else weights[i] for i in ids])
        self.parts.append(obj)
        return obj

    def source_cloth(self, name, roughness):
        directory = self.assets / "clothes" / name
        image = load_texture(directory / (name + "_diffuse.png"))
        n = directory / (name + "_normal.png")
        return self.mat(name.replace("_", " "), (0.12, 0.13, 0.17), roughness, image=image,
                        normal=load_texture(n, True) if n.is_file() else None)

    def clothes(self):
        name = self.name
        denim = self.proxy("clothes", "female_casualsuit01")
        suit = self.proxy("clothes", "female_elegantsuit01")
        denim_upper, denim_lower = sorted(denim.groups, key=lambda group: max(denim.mesh.vertices[i].y for i in group), reverse=True)
        suit_upper, suit_lower = sorted(suit.groups, key=lambda group: max(suit.mesh.vertices[i].y for i in group), reverse=True)
        color = self.spec["tone"]
        fabric = self.mat("Needle woven fabric", color, 0.86 if name == "Nora" else 0.77,
                          image=cloth_texture(self.name + " fabric", color, self.work, self.spec["age"]))
        pelvis = self.rig.data.bones["pelvis"].head_local.z

        if name == "Nora":
            pants = self.build_proxy(denim, "High rise indigo denim", self.source_cloth("female_casualsuit01", 0.79), denim_lower)
            top = fitted_shirt(self, suit, suit_upper, fabric, pants)
            chest_badge(self, top)
            collar = self.rig.data.bones["neck_01"].head_local.z
            mask = set(denim.hide)
            for index in self.source.body.groups["body"]:
                x, _, z = self.world[index]
                if abs(x) < .182 and pelvis + .061 < z < collar - .085:
                    mask.add(index)
            for index in mask:
                x, y, z = self.world[index]
                v_width = min(.057, max(0, z - collar + .169) * .39)
                if y >= .012 or abs(x) >= v_width:
                    self.mask.add(index)
        elif name == "June":
            def cropped(point):
                heel = max(0.0, pelvis + 0.23 - point.z)
                lift = min(0.076, heel * 0.46) if abs(point.x) < 0.19 else min(0.025, heel * 0.26)
                return Vector((point.x * 1.036, point.y * 1.054, point.z + lift))

            top = self.build_proxy(suit, "Cropped olive field jacket", fabric, suit_upper, cropped)
            lining = self.mat("Tucked rust rib cotton", (0.108, 0.057, 0.047), 0.84,
                              image=cloth_texture("June shirt lining", (0.108, 0.057, 0.047), self.work, 812))
            collar = self.rig.data.bones["neck_01"].head_local.z
            self.build_proxy(denim, "Tucked crew neck camera shirt", lining, denim_upper,
                             lambda p: Vector((p.x * 0.906, p.y * 0.913, p.z - 0.014)),
                             filter_face=lambda p: p.z < pelvis + 0.267 or (p.z > collar - 0.176 and abs(p.x) < 0.086))
            def waist(p):
                amount = max(0.0, min(1.0, (p.z - pelvis + 0.148) / 0.166))
                return Vector((p.x * (1 + 0.036 * amount), p.y * (1 + 0.048 * amount), p.z + 0.019 * amount))
            scouting_denim = self.source_cloth("female_casualsuit01", 0.82)
            tint_image_material(scouting_denim, (0.56, 0.68, 0.76))
            self.build_proxy(denim, "Fitted slate scouting jeans", scouting_denim, denim_lower, waist)
            self.mask.update(suit.hide | denim.hide)
        else:
            top = self.build_proxy(suit, "Paneled theater dress bodice", fabric, suit_upper)
            def flare(point):
                amount = max(0.0, pelvis + 0.08 - point.z)
                return Vector((point.x * (1 + amount * 0.62), point.y * (1 + amount * 0.37), point.z - amount * 0.11))

            skirt = self.build_proxy(suit, "Merlot swing skirt", fabric, suit_lower, flare)
            self.mask.update(suit.hide)
            self.skirt = Surface(skirt)
        shoe = self.proxy("clothes", self.shoe_name)
        # Sock islands are separate from the upper and can use costume-specific materials.
        shoe_groups = set.union(*(group for group in shoe.groups if len(group) != 144))
        footwear = self.source_cloth(self.shoe_name, 0.66)
        if name == "Tess":
            footwear = self.mat("Dark cordovan lace up shoes", (0.066, 0.024, 0.024), 0.43)
            sock = self.mat("Charcoal dress stockings", (0.034, 0.025, 0.029), 0.75)
            sock_groups = set.union(*(group for group in shoe.groups if len(group) == 144))
            self.build_proxy(shoe, "Dark dress stockings", sock, sock_groups)
        self.build_proxy(shoe, "Leather footwear", footwear, shoe_groups)
        self.mask.update(shoe.hide)
        self.shoe_floor = min(vertex.co.z for vertex in self.parts[-1].data.vertices)
        self.add_tailoring(top)

    def add_tailoring(self, top):
        surface = Surface(top)
        pelvis = self.rig.data.bones["pelvis"].head_local.z
        collar = self.rig.data.bones["neck_01"].head_local.z
        seam_material = self.mat("Matched contrast stitching", self.spec["seam"], 0.74)
        button = self.mat("Oxidized brass fasteners", (0.319, 0.181, 0.069), 0.34, 0.72)
        inset = self.mat("Button eyelets", (0.074, 0.055, 0.038), 0.61)
        z_bottom = pelvis + (0.16 if self.name == "June" else 0.109)
        z_top = collar - 0.053
        lines = []

        def stroke(points, radius, index=0):
            resolved = []
            for x, z in points:
                try:
                    resolved.append(surface.front(x, z, radius * 0.9 + 0.0004))
                except ValueError:
                    if len(resolved) > 1:
                        lines.append((resolved, [radius] * len(resolved), index))
                    resolved = []
            if len(resolved) > 1:
                lines.append((resolved, [radius] * len(resolved), index))

        for side in (-1, 1):
            stroke([(0.008 * side, z_bottom + (z_top - z_bottom) * i / 23) for i in range(24)], 0.00155)
        for index in range(6):
            z = z_bottom + 0.035 + (z_top - z_bottom - 0.05) * index / 5
            x = 0.001
            try:
                pos = surface.front(x, z, 0.003)
            except ValueError:
                continue
            ring = [pos + Vector((0.0041 * math.cos(i * math.tau / 12), -0.0008, 0.0041 * math.sin(i * math.tau / 12))) for i in range(13)]
            lines.append((ring, [0.0017] * len(ring), 1))
            lines.append(([pos + Vector((-0.002, -0.0028, 0)), pos + Vector((0.002, -0.0028, 0))], [0.0009] * 2, 2))

        if self.name == "June":
            for side in (-1, 1):
                z = z_bottom + 0.094
                pocket = [(side * x, z + height) for x, height in ((0.043, 0.01), (0.106, 0.01), (0.104, -0.05), (0.051, -0.05), (0.043, 0.01))]
                for a, b in zip(pocket, pocket[1:]):
                    stroke([(a[0] + (b[0] - a[0]) * i / 7, a[1] + (b[1] - a[1]) * i / 7) for i in range(8)], 0.0013)
        elif self.name == "Tess":
            stroke([(-0.113 + 0.226 * i / 39, z_bottom + 0.013) for i in range(40)], 0.0034, 1)
            pin_z = collar - 0.143
            stroke([(-0.091 + 0.012 * math.cos(i * math.tau / 20), pin_z + 0.012 * math.sin(i * math.tau / 20)) for i in range(21)], 0.0019, 1)
            for i in range(3):
                stroke([(-0.098 + i * 0.007, pin_z - 0.007), (-0.098 + i * 0.007, pin_z + 0.005)], 0.0012, 1)
        else:
            for side in (-1, 1):
                stroke([(side * (.047 + .022 * (i / 16 - .28) ** 2), z_bottom + .032 + .162 * i / 16)
                        for i in range(17)], .00115)
        if lines:
            vertices, faces, uv, indices = tube_mesh(lines, 6)
            tailored = make_object("Hand stitched seams and buttons", self.tag + ".seams", self.export,
                                   vertices, faces, uv, [seam_material, button, inset], indices)
            bind_skin(tailored, self.rig, [surface.weights_at(point) for point in vertices])
            self.parts.append(tailored)

    def skin(self):
        skin_name, skin_file = self.spec["skin"]
        texture = load_texture(self.assets / "skins" / skin_name / skin_file)
        material = self.mat("Face neck and hands", (0.39, 0.242, 0.193), 0.56, image=texture)
        tint_image_material(material, {"Nora": (0.84, 0.79, 0.75), "June": (0.74, 0.66, 0.57),
                                      "Tess": (0.77, 0.70, 0.64)}[self.name])
        shader = material.node_tree.nodes.get("Principled BSDF")
        shader.inputs["Subsurface Weight"].default_value = 0.081
        shader.inputs["Subsurface Radius"].default_value = (1.0, 0.35, 0.18)
        shader.inputs["Subsurface Scale"].default_value = 0.025
        base = self.source.body
        polygons = [face for face in base.faces if face[0] == "body" and not all(i in self.mask for i in face[1])]
        ids, vertices, faces, uv = subgroup(base, self.world, polygons)
        obj = make_object("Anatomical face and hands", self.tag + ".skin", self.export, vertices, faces, uv, [material])
        bind_skin(obj, self.rig, [self.source.weights[i] for i in ids])
        self.parts.append(obj)
        self.measured_head_top = max(point.z for point in vertices)
        self.head_surface = Surface(obj)

    def face_features(self):
        iris = self.spec["eyes"]
        texture = load_texture(self.assets / "eyes" / "materials" / (iris + "_eye.png"))
        texture = eye_tone(texture, self.name, self.work)
        eyes = self.mat("Sclera iris and pupil", (0.7, 0.69, 0.63), 0.38 if self.name == "Nora" else 0.31, image=texture)
        eyes.node_tree.nodes.get("Principled BSDF").inputs["Specular IOR Level"].default_value = 0.16
        tint_image_material(eyes, (0.79, 0.79, 0.78))
        eye = self.proxy("eyes", "high-poly")
        # The other islands are refractive corneas. The opaque game material uses the iris and sclera globes.
        globes = set.union(*(group for group in eye.groups if len(group) == 276))
        eye_vertices, _ = eye.fit(self.shape, self.ground, self.factor, self.source.weights)
        centers = {sign: average(eye_vertices[i] for i in globes if eye_vertices[i].x * sign > 0) for sign in (-1, 1)}
        gaze = {"Nora": (-0.18, 0.10), "June": (0.065, 0.014), "Tess": (0.09, 0.045)}[self.name]
        gaze_rotation = Quaternion((0, 0, 1), gaze[0]) @ Quaternion((1, 0, 0), gaze[1])
        def offset_globe(point):
            center = centers[-1 if point.x < 0 else 1]
            return center + gaze_rotation @ (point - center)
        self.build_proxy(eye, "Eyeballs", eyes, globes, offset_globe, pinned="head")
        for category, key, threshold in (("eyebrows", "brows", 0.28), ("eyelashes", "lashes", 0.28)):
            item = self.spec[key]
            texture = load_texture(self.assets / category / item / (item + ".png"))
            base = self.mat(category.capitalize() + " fibers", (0.016, 0.011, 0.008), 0.64, image=texture)
            alpha_mask(base, threshold)
            self.build_proxy(self.proxy(category, item), category.capitalize(), base, pinned="head")
        if self.name == "Nora":
            self.eyebrow_fibers(centers)
        if self.name == "Tess":
            self.ear_studs()

    def eyebrow_fibers(self, centers):
        rng = random.Random(317)
        curves = []
        colors = (self.mat("Soft brow filaments", (0.024, 0.013, 0.009), 0.79),
                  self.mat("Sparse brown brow fibers", (0.048, 0.026, 0.014), 0.81))
        for sign, center in centers.items():
            for sample in range(65):
                u = (sample + 0.5) / 65
                x = abs(center.x) - 0.016 + 0.039 * u
                z = center.z + 0.011 + 0.006 * math.sin(math.pi * u) + rng.uniform(-0.0012, 0.0016)
                try:
                    root = self.head_surface.front(sign * x, z, 0.0005)
                    tip = self.head_surface.front(sign * (x + 0.0036 * u + 0.0012), z + rng.uniform(0.0005, 0.003), 0.0005)
                except ValueError:
                    continue
                curve = [root, root.lerp(tip, 0.50) + Vector((0, -0.00036, 0)), tip]
                curves.append((curve, (0.00022, 0.00017, 0.000056), rng.randrange(2)))
        points, faces, uv, indices = tube_mesh(curves, 4)
        obj = make_object("Brows with tapered fibers", self.tag + ".brow-fibers", self.export,
                          points, faces, uv, colors, indices)
        bind_skin(obj, self.rig, [{"head": 1.0}] * len(points))
        self.parts.append(obj)

    def ear_studs(self):
        gold = self.mat("Brushed brass deco studs", (0.342, 0.204, 0.085), 0.44, 0.67)
        draft = PropDraft()
        top = self.measured_head_top
        cheek = self.rig.data.bones["head"].head_local
        for sign in (-1, 1):
            for x in (0.073, 0.070, 0.066):
                try:
                    ear = self.head_surface.front(sign * x, top - 0.181, 0.002)
                    break
                except ValueError:
                    ear = None
            if ear is None:
                ear = Vector((sign * 0.072, cheek.y, top - 0.185))
            draft.lathe(ear, [(0.001, 0.0), (0.0042, 0.0007), (0.0042, 0.0025), (0.001, 0.0034)], 0, "y", (0.76, 1.0), 16)
        obj = make_object("Matched theater stud earrings", self.tag + ".ear-studs", self.export,
                          draft.points, draft.faces, draft.uv, [gold], draft.indices)
        bind_skin(obj, self.rig, [{"head": 1.0}] * len(draft.points))
        self.parts.append(obj)

    def hair(self):
        style = self.spec["hair"]
        directory = self.assets / "hair" / style
        filepath = next(directory.glob("*diffuse.png"))
        image = load_texture(filepath)
        base = self.mat("Layered hair cards", (0.025, 0.012, 0.007), 0.74 if self.name == "Nora" else 0.61, image=image)
        base.node_tree.nodes.get("Principled BSDF").inputs["Specular IOR Level"].default_value = 0.10
        if self.name == "June":
            tint_image_material(base, (0.40, 0.47, 0.50))
        elif self.name == "Tess":
            tint_image_material(base, (0.68, 0.58, 0.50))
        alpha_mask(base, 0.34 if self.name == "Nora" else (0.27 if self.name == "June" else 0.39))
        head = self.rig.data.bones["head"].head_local
        top = self.measured_head_top
        if self.name == "June":
            material = self.mat("Matte undercut scalp", (0.013, 0.011, 0.008), 0.91)
            body = self.source.body
            def undercut(i):
                p = self.world[i]
                faceward = max(0.0, min(1.0, (head.y + 0.015 - p.y) / 0.090))
                above_ear = abs(p.x) < 0.059 or p.z > top - 0.093
                return above_ear and p.z > top - 0.127 + faceward * 0.105
            surface_faces = [face for face in body.faces if face[0] == "body" and all(undercut(i) for i in face[1])]
            _, points, faces, uv = subgroup(body, self.world, surface_faces)
            center = Vector((0, head.y, top - 0.087))
            points = [point + (point - center).normalized() * 0.00023 for point in points]
            obj = make_object("Short undercut beneath the sweep", self.tag + ".undercut", self.export,
                              points, faces, uv, [material])
            bind_skin(obj, self.rig, [{"head": 1.0}] * len(points))
            self.parts.append(obj)
        if self.name == "Nora":
            def shape_hair(p):
                fade = max(0.0, min(1.0, (p.z - head.z + 0.03) / 0.20))
                return Vector((p.x * (1 + 0.09 * fade), head.y + (p.y - head.y) * 1.057, p.z + 0.009 * fade))
        elif self.name == "June":
            def shape_hair(p):
                lift = max(0.0, 1 - abs(p.z - top) / 0.115)
                return Vector((p.x + lift * 0.011, p.y, p.z + lift * 0.010))
        else:
            def shape_hair(p):
                start = top - 0.15
                if p.z >= start:
                    return p
                distance = start - p.z
                return Vector((p.x * (1 + 0.065 * math.sin(52.0 * distance)) +
                               0.014 * math.sin(43.0 * distance), p.y + 0.019 * math.sin(46.0 * distance),
                               start - distance * 0.76))
        hair = self.build_proxy(self.proxy("hair", style), "Shaped alpha hair cards", base, offset=shape_hair, pinned="head")
        if self.name == "Tess":
            smoothing = hair.modifiers.new("Softened continuous hair waves", "SUBSURF")
            smoothing.levels = 1
            hair.modifiers.move(len(hair.modifiers) - 1, 0)
            select(hair)
            bpy.ops.object.modifier_apply(modifier=smoothing.name)
        self.add_hair_locks(hair, head, top)

    def add_hair_locks(self, hair, head, top):
        rng = random.Random(670 + self.spec["age"])
        colors = {"Nora": [(0.012, 0.006, 0.004), (0.020, 0.011, 0.007), (0.009, 0.005, 0.004)],
                  "June": [(0.016, 0.014, 0.014), (0.025, 0.023, 0.023), (0.009, 0.008, 0.008)],
                  "Tess": [(0.105, 0.044, 0.023), (0.144, 0.069, 0.033), (0.068, 0.028, 0.016)]}
        materials = [self.mat(f"Hair fiber {n + 1}", color, 0.70 + n * 0.03) for n, color in enumerate(colors[self.name])]
        for material in materials:
            material.node_tree.nodes.get("Principled BSDF").inputs["Specular IOR Level"].default_value = 0.18
        surface = Surface(hair)
        curls = []
        if self.name == "Nora":
            # Curl families follow the fitted silhouette and become tighter near the hairline.
            for index in range(245):
                angle = index * 2.3999632297
                polar = 0.12 + 1.42 * ((index + 0.5) / 245) ** 0.62
                direction = Vector((math.sin(polar) * math.cos(angle), math.sin(polar) * math.sin(angle), math.cos(polar)))
                center = Vector((0, head.y + 0.010, top - 0.086))
                hit, normal, _, _ = surface.bvh.ray_cast(center + direction * 0.50, -direction, 0.49)
                if hit is None:
                    continue
                tangent = Vector((0, 0, -1)).cross(normal).normalized()
                down = normal.cross(tangent).normalized()
                phase = rng.random() * math.tau
                radius = rng.uniform(0.0033, 0.0072)
                length = rng.uniform(0.010, 0.023)
                turns = rng.uniform(0.57, 1.45)
                for fiber in range(3):
                    spread = rng.uniform(-0.0018, 0.0018)
                    thickness = rng.uniform(0.00029, 0.00064)
                    points = []
                    for i in range(16):
                        f = i / 15
                        twist = phase + math.tau * turns * f + fiber * 0.23
                        root_fade = min(1.0, 0.19 + f * 5.0)
                        relief = -0.0014 * (1 - root_fade) + (0.0006 + radius * (0.20 + 0.36 * math.sin(f * math.pi))) * root_fade
                        points.append(hit + normal * (relief + 0.30 * spread) +
                                      down * (length * f + radius * math.sin(twist) * root_fade) +
                                      tangent * ((radius * math.cos(twist) + spread * (1 + f)) * root_fade))
                    curls.append((points, [thickness * (1 - 0.78 * (i / 15) ** 2) for i in range(16)], (index + fiber) % 3))
        else:
            # Fitted backlight fibers follow the side and crown rather than floating over the forehead.
            count = 36 if self.name == "June" else 61
            center = Vector((0, head.y + 0.021, top - 0.086))
            for index in range(count):
                angle = rng.uniform(-0.43, math.pi + 0.43)
                length = rng.uniform(0.23, 0.53) if self.name == "June" else rng.uniform(0.56, 0.94)
                begin = rng.uniform(0.24, 0.96)
                points = []
                for sample in range(18):
                    fraction = sample / 17
                    polar = begin + length * fraction
                    theta = angle + (0.19 if self.name == "June" else 0.12 * math.sin(6.0 * fraction)) * fraction
                    direction = Vector((math.sin(polar) * math.cos(theta), math.sin(polar) * math.sin(theta), math.cos(polar)))
                    hit, normal, _, _ = surface.bvh.ray_cast(center + direction * 0.50, -direction, 0.495)
                    if hit is not None:
                        if not points or (hit - points[-1]).length < 0.04:
                            points.append(hit + normal * (0.0014 + 0.0012 * math.sin(fraction * math.pi)))
                if len(points) > 6:
                    radii = [rng.uniform(0.00042, 0.00096) * math.sin(math.pi * (i + 0.25) / len(points)) for i in range(len(points))]
                    curls.append((points, radii, index % 3))
        points, faces, uv, indices = tube_mesh(curls, 4 if self.name == "Nora" else 5)
        if points:
            obj = make_object("Hand directed hair locks", self.tag + ".hair-fibers", self.export, points, faces, uv, materials, indices)
            bind_skin(obj, self.rig, [{"head": 1.0}] * len(points))
            self.parts.append(obj)


class PropDraft:
    def __init__(self):
        self.points, self.faces, self.uv, self.indices = [], [], [], []

    def poly(self, ids, material):
        self.faces.append(ids)
        self.uv.append(((0, 0), (1, 0), (1, 1), (0, 1))[:len(ids)])
        self.indices.append(material)

    def box(self, center, dimensions, material):
        a = len(self.points)
        for x, y, z in ((-1, -1, -1), (1, -1, -1), (1, 1, -1), (-1, 1, -1),
                         (-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)):
            self.points.append(center + Vector((x * dimensions[0], y * dimensions[1], z * dimensions[2])) * 0.5)
        for face in ((0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)):
            self.poly(tuple(a + index for index in face), material)

    def lathe(self, center, profile, material, axis="z", gain=(1, 1), sides=40):
        base = len(self.points)
        previous = None
        for ring, (radius, depth) in enumerate(profile):
            for step in range(sides):
                angle = step * math.tau / sides
                x, y = radius * math.cos(angle) * gain[0], radius * math.sin(angle) * gain[1]
                self.points.append(center + (Vector((x, y, depth)) if axis == "z" else Vector((x, -depth, y))))
            if previous is not None:
                start = base + (ring - 1) * sides
                for step in range(sides):
                    i = (step + 1) % sides
                    self.poly((start + step, start + i, start + sides + i, start + sides + step), material)
            previous = depth


def prop(person):
    if person.name == "Tess":
        return
    rig = person.rig
    pose_character(rig, person.name, "Idle", 0)
    hand = rig.pose.bones["hand_r"]
    rig["RoleGripRotation"] = tuple(hand.matrix.to_quaternion())
    draft = PropDraft()
    if person.name == "Nora":
        materials = [person.mat("Walnut serving tray", (0.112, 0.048, 0.020), 0.50),
                     person.mat("Antique tray rim", (0.26, 0.113, 0.039), 0.36, 0.56),
                     person.mat("Ivory restaurant ceramic", (0.76, 0.721, 0.584), 0.25),
                     person.mat("Espresso and crema", (0.145, 0.049, 0.015), 0.34)]
        center = Vector((0.003, hand.head.y - 0.088, hand.head.z + 0.033))
        draft.lathe(center, [(0.004, -0.006), (0.159, -0.006), (0.174, -0.002), (0.174, 0.006),
                            (0.165, 0.011), (0.153, 0.001), (0.004, 0.001)], 0, gain=(1.16, 0.81))
        draft.lathe(center, [(0.173, 0.005), (0.173, 0.009), (0.170, 0.013), (0.166, 0.012)], 1, gain=(1.16, 0.81))
        for x, y in ((-0.057, -0.026), (0.059, 0.027)):
            saucer = center + Vector((x, y, 0.007))
            draft.lathe(saucer, [(0.003, 0), (0.048, 0), (0.054, 0.004), (0.051, 0.006), (0.010, 0.004)], 2)
            draft.lathe(saucer, [(0.020, 0.005), (0.026, 0.009), (0.034, 0.042),
                                (0.032, 0.043), (0.030, 0.037), (0.026, 0.012)], 2)
            draft.lathe(saucer, [(0.001, 0.036), (0.031, 0.036)], 3)
            handle = [saucer + Vector((0.034 + 0.014 * math.sin(i * math.pi / 15), 0,
                                       0.025 + 0.010 * math.cos(i * math.pi / 15))) for i in range(16)]
            points, faces, uv, slots = tube_mesh([(handle, [0.0034] * len(handle), 2)], 8)
            offset = len(draft.points)
            draft.points.extend(points)
            draft.faces.extend(tuple(offset + i for i in face) for face in faces)
            draft.uv.extend(uv)
            draft.indices.extend(slots)
        name = "Walnut tray with two espresso cups"
    else:
        materials = [person.mat("Black pebble camera leather", (0.035, 0.033, 0.030), 0.59),
                     person.mat("Camera housing aluminum", (0.31, 0.34, 0.36), 0.32, 0.75),
                     person.mat("Blue coated optical glass", (0.046, 0.122, 0.142), 0.20, 0.38),
                     person.mat("Vulcanized focus ring", (0.014, 0.017, 0.020), 0.57),
                     person.mat("Lettered dial highlights", (0.75, 0.72, 0.60), 0.36)]
        center = hand.head + Vector((0.051, -0.080, 0.039))
        draft.box(center, (0.142, 0.066, 0.093), 0)
        draft.box(center + Vector((0, 0, 0.044)), (0.145, 0.068, 0.017), 1)
        draft.box(center + Vector((0, 0, -0.043)), (0.142, 0.068, 0.009), 1)
        draft.box(center + Vector((-0.063, -0.033, -0.004)), (0.027, 0.027, 0.072), 3)
        lens = center + Vector((0.014, -0.027, -0.007))
        draft.lathe(lens, [(0.038, 0), (0.037, 0.010), (0.034, 0.016), (0.036, 0.029), (0.036, 0.060), (0.032, 0.070), (0.028, 0.070)], 3, "y")
        draft.lathe(lens, [(0.0368, 0.037), (0.037, 0.046), (0.0367, 0.050)], 1, "y")
        draft.lathe(lens, [(0.028, 0.068), (0.022, 0.067), (0.014, 0.070), (0.001, 0.071)], 2, "y")
        draft.lathe(center + Vector((-0.048, 0.003, 0.051)), [(0.012, 0), (0.011, 0.005), (0.009, 0.006), (0.001, 0.006)], 1)
        draft.lathe(center + Vector((-0.034, -0.015, 0.052)), [(0.006, 0), (0.006, 0.004), (0.001, 0.004)], 4)
        draft.box(center + Vector((0.044, -0.036, 0.039)), (0.033, 0.006, 0.016), 3)
        draft.box(center + Vector((0.044, -0.040, 0.039)), (0.027, 0.003, 0.011), 2)
        draft.box(center + Vector((0.039, 0.038, 0.028)), (0.034, 0.009, 0.021), 3)
        draft.box(center + Vector((0.030, 0.036, -0.012)), (0.066, 0.003, 0.043), 2)
        name = "Working 35mm rangefinder prop"
    to_rest = hand.bone.matrix_local @ hand.matrix.inverted()
    rest_points = [to_rest @ vertex for vertex in draft.points]
    obj = make_object(name, person.tag + ".job-prop", person.export, rest_points, draft.faces, draft.uv, materials, draft.indices)
    bind_skin(obj, rig, [{"hand_r": 1.0}] * len(draft.points))
    person.parts.append(obj)
    reset_pose(rig)


def look_at(obj, target):
    obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def studio(person, collection):
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 20
    scene.cycles.use_denoising = True
    scene.render.image_settings.file_format = "PNG"
    scene.render.resolution_x = 690
    scene.render.resolution_y = 920
    scene.render.resolution_percentage = 100
    scene.world = bpy.data.worlds.new("Street reflected studio environment")
    scene.world.use_nodes = True
    background = scene.world.node_tree.nodes.get("Background")
    background.inputs["Color"].default_value = (0.18, 0.205, 0.236, 1)
    background.inputs["Strength"].default_value = 0.33
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Medium High Contrast"

    themed = {"Nora": (0.118, 0.157, 0.137), "June": (0.178, 0.131, 0.098), "Tess": (0.125, 0.112, 0.156)}
    floor_height = person.shoe_floor - 0.004
    profile = [(-12, floor_height), (1.75, floor_height)]
    profile.extend((1.75 + 1.45 * math.sin(step * math.pi / 32), floor_height + 1.45 * (1 - math.cos(step * math.pi / 32))) for step in range(1, 17))
    profile.append((3.20, floor_height + 9))
    background = material("Studio cycle", "reference.studio-floor", themed[person.name], 0.86)
    make_object("Cyclorama floor", "reference.cyclorama", collection,
                [(x, y, z) for y, z in profile for x in (-12, 12)],
                [(2*i, 2*i+1, 2*i+3, 2*i+2) for i in range(len(profile)-1)], materials=[background])

    def area(name, position, power, size, color, target):
        data = bpy.data.lights.new(name, "AREA")
        obj = bpy.data.objects.new(name, data)
        collection.objects.link(obj)
        obj.location = position
        obj.data.energy, obj.data.size, obj.data.color = power, size, color
        look_at(obj, target)

    area("Window key", (2.0, -3.0, 3.1), 550, 2.1, (1.0, 0.93, 0.84), (0, 0, 1.27))
    area("Soft street bounce", (-2.2, -1.5, 2.1), 226, 2.4, (0.80, 0.90, 1.0), (0, 0, 1.18))
    area("Warm hair edge", (0.9, 1.6, 2.65), 350, 1.48, (1.0, 0.79, 0.62), (0, 0, 1.36))
    area("Camera eye catchlight", (-0.38, -1.5, 1.94), 9, 0.19, (1.0, 0.93, 0.88), (0, 0, 1.6))
    camera = bpy.data.objects.new("Portrait and costume camera", bpy.data.cameras.new("Portrait and costume camera"))
    camera.data.lens = 69
    collection.objects.link(camera)
    scene.camera = camera
    return camera


def frame_camera(person, camera, view):
    height = person.spec["height"]
    if view in {"Portrait", "SideLight"}:
        camera.location = (0.57, -1.45, height - 0.025)
        camera.data.lens = 128
        look_at(camera, (0.0, -0.018, height - 0.146))
    elif view == "Costume":
        camera.location = (1.16, -4.60, 1.42)
        camera.data.lens = 74
        look_at(camera, (0.0, -0.026, height * 0.51))
    else:
        camera.location = (-1.65, -3.71, 1.43)
        camera.data.lens = 67
        look_at(camera, (0.0, -0.065, height * 0.53))


def build(name, human, args):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    export = bpy.data.collections.new("Export")
    export["antMergeSkin"] = True
    export["antId"] = f"alder-creek.people.{name.lower()}.resident"
    export["antName"] = name
    scene.collection.children.link(export)
    reference = bpy.data.collections.new("Reference Lighting")
    scene.collection.children.link(reference)
    scene["AlderCreekRole"] = PEOPLE[name]["role"]
    scene["CharacterAge"] = PEOPLE[name]["age"]
    person = Resident(name, human, args.system, args.work, export)
    person.clothes()
    person.skin()
    person.face_features()
    person.hair()
    author_detail(name, export, args.system / "clothes/female_elegantsuit01/female_elegantsuit01_normal.png", args.work)
    prop(person)
    actions = author_actions(person.rig, person.name, person.spec["clip"])
    from ResidentStyle import finish_resident
    finish_resident(name, export, person.rig, args.work)
    # Record designer knobs with the source rig while keeping export mesh topology baked.
    source_info = bpy.data.texts.new("Alder Creek character notes")
    source_info.write(json.dumps({"identity": person.tag, "role": person.spec["role"], "meters": person.spec["height"],
                                  "targets": person.spec["targets"], "clips": list(actions)}, indent=2))
    camera = studio(person, reference)
    frame_camera(person, camera, "Costume")
    bpy.ops.file.pack_all()
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = "NONE"
    select(person.rig)
    bpy.ops.wm.save_as_mainfile(filepath=str(args.blends / (name + ".blend")), compress=True)
    export_person(args.glb / (name + ".glb"))
    if not args.no_render:
        for view, shot in (("Portrait", "Idle"), ("Costume", "Idle"), ("Action", person.spec["clip"]), ("SideLight", "Idle")):
            person.rig.animation_data.action = actions[shot]
            scene.frame_set(0 if shot == "Idle" else CLIPS[shot] // 2)
            frame_camera(person, camera, view)
            if view == "SideLight":
                key = bpy.data.objects["Window key"]
                key.location = (3.15, -0.72, 2.44)
                key.data.energy, key.data.size = 480, 1.32
                look_at(key, (0, 0, 1.41))
                bpy.data.lights["Soft street bounce"].energy = 95
                bpy.data.lights["Warm hair edge"].energy = 255
            scene.render.filepath = str(args.reference / (name + "-" + view + ".png"))
            bpy.ops.render.render(write_still=True)
    print("AlderCreekPerson " + json.dumps({"name": name, "meshParts": len(person.parts),
          "bones": len(person.rig.data.bones), "animations": list(actions)}), flush=True)


def main():
    parser = argparse.ArgumentParser()
    for key in ("mpfb", "system", "work", "blends", "glb", "reference"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--person", choices=PEOPLE, action="append")
    parser.add_argument("--no-render", action="store_true")
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    for path in (args.work, args.blends, args.glb, args.reference):
        path.mkdir(parents=True, exist_ok=True)
    human = HumanSource(args.mpfb)
    for name in args.person or PEOPLE:
        build(name, human, args)


if __name__ == "__main__":
    main()
