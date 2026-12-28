"""Bind-space hair, tailoring and jewellery for the three adult residents."""

from pathlib import Path
import math
import random
import sys

from mathutils import Vector

SOURCE = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(SOURCE), str(SOURCE / "Districts")]
from PeopleMesh import Surface, bind_skin, material, make_object, tube_mesh
from CoachSurface import Shell, samples, arc
from ResidentFeatures import refine_face, refine_quads


def finish_resident(name, export, rig, work):
    parts = {obj["antId"].split(".")[-1]: obj for obj in export.all_objects if obj.type == "MESH"}
    eye = refine_face(name, parts, rig, work)
    costume = Costume(name, parts, rig, export, eye)
    costume.style()
    costume.dress()
    return eye


class Costume:
    def __init__(self, name, parts, rig, collection, eye):
        self.name, self.parts, self.rig, self.collection = name, parts, rig, collection
        self.id = "alder-creek.people." + name.lower()
        self.z, self.y = eye.z, eye.y
        self.rng = random.Random({"Nora": 177, "Tess": 321, "June": 496}[name])
        self.gold = self.mat("Satin brass", (0.709, 0.397, 0.108), 0.28, 0.76)
        self.pearl = self.mat("Pearl enamel", (0.83, 0.726, 0.531), 0.275, 0.065)
        self.velvet = self.mat("Lacquer", (0.205, 0.025, 0.016), 0.304, 0.136)
        self.silk = self.mat(
            "Neckerchief",
            {"Nora": (0.602, 0.059, 0.022), "June": (0.433, 0.165, 0.046), "Tess": (0.447, 0.064, 0.074)}[name],
            0.517,
        )
        self.silk["antFabricSheen"] = 0.468
        self.hair = []
        for i, color in enumerate(
            {
                "Nora": [(0.014, 0.007, 0.005), (0.026, 0.012, 0.007), (0.045, 0.020, 0.012)],
                "June": [(0.022, 0.013, 0.011), (0.048, 0.027, 0.021), (0.071, 0.037, 0.022)],
                "Tess": [(0.089, 0.026, 0.012), (0.147, 0.049, 0.019), (0.225, 0.081, 0.031)],
            }[name]
        ):
            m = self.mat(f"Brushed lock {i}", color, 0.578)
            m["antFabricSheen"] = 0.225
            m.node_tree.nodes.get("Principled BSDF").inputs["Specular IOR Level"].default_value = 0.17
            self.hair.append(m)

    def mat(self, name, color, rough, metal=0):
        return material(name, self.id + ".material." + name.lower().replace(" ", "-"), color, rough, metal)

    def attach(self, shape, anchor):
        if not shape.faces:
            return
        obj = shape.finish(self.collection)
        obj.data.uv_layers.active.name = self.parts["skin"].data.uv_layers.active.name
        if isinstance(anchor, str):
            bind_skin(obj, self.rig, [{anchor: 1.0}] * len(shape.vertices))
        else:
            bind_skin(obj, self.rig, [anchor(Vector(v)) for v in shape.vertices])
        self.parts[obj["antId"].split(".")[-1]] = obj

    def curls(self, curves):
        if not curves:
            return
        points, faces, uv, indices = tube_mesh(curves, 5)
        obj = make_object(
            "Swept and tucked locks", self.id + ".sweep", self.collection, points, faces, uv, self.hair, indices
        )
        bind_skin(obj, self.rig, [{"head": 1.0}] * len(points))

    def style(self):
        name, rng, z, y = self.name, self.rng, self.z, self.y
        crown = Shell("Parting and underlayer", self.id + ".parting", 0.4)
        base_y = y + 0.084
        radius = {"Nora": 0.094, "June": 0.081, "Tess": 0.089}[name]
        top = {"Nora": 0.139, "June": 0.119, "Tess": 0.136}[name]

        def scalp(t, v):
            a = 0.10 + (0.996 + 0.704 * (1 - math.cos(t)) + 0.036 * math.sin(t * 3)) * v
            return (
                radius * math.sin(a) * math.sin(t),
                base_y - radius * 1.144 * math.sin(a) * math.cos(t),
                z + 0.009 + (top - 0.009) * math.cos(a),
            )

        crown.sheet(arc(66), samples(0, 1, 19), scalp, (0, 1, 1), self.hair[0])
        crown.oval((0, base_y, z + top - 0.006), (0.03, 0.033, 0.008), self.hair[0], 10, 24)
        detail = Shell("Earrings and hair dressing", self.id + ".hairdress", 0.2)
        strokes = []
        if name == "Nora":
            # Clusters at the back give the tight curls a continuous silhouette.
            for j in range(78):
                a = 2.39996323 * j
                t = math.acos(1 - 2 * (j + 0.5) / 78)
                x0 = 0.052 * math.sin(t) * math.cos(a)
                y0 = base_y + 0.068 + 0.047 * math.sin(t) * math.sin(a)
                z0 = z + 0.122 + 0.058 * math.cos(t)
                r = rng.uniform(0.012, 0.022)
                crown.oval((x0, y0, z0), (r, r * 1.13, r * 0.97), self.hair[j % 2], 7, 11)
                for k in range(5):
                    phase = rng.uniform(0, math.tau)
                    line = [
                        Vector(
                            (
                                x0 + 1.08 * r * math.sin(t0) * math.cos(phase + t0 * 2.3),
                                y0 + 1.18 * r * math.sin(t0) * math.sin(phase + t0 * 2.3),
                                z0 + r * math.cos(t0),
                            )
                        )
                        for t0 in samples(0.14, 2.97, 11)
                    ]
                    strokes.append((line, [0.00163] * (len(line) - 1) + [0.0003], rng.choice([0, 1, 2])))

            def band(t, v):
                w = 0.096 + 0.004 * math.sin(math.pi * v) + 0.0014 * math.sin(4 * math.pi * v + t)
                return (
                    w * math.sin(t),
                    base_y - 1.182 * w * math.cos(t),
                    z + 0.039 + 0.012 * math.cos(t) + 0.032 * v + 0.006 * math.sin(t),
                )

            detail.sheet(arc(92), samples(0, 1, 13), band, (0, 1, 0), self.silk)
            for v in (0.1, 0.207, 0.856):
                detail.hose([band(a, v) for a in arc(100)], 0.00084, self.pearl, 6)
            knot = Vector(band(-0.51, 0.48))
            for sign in (-1, 1):

                def bow(t, v):
                    return knot + Vector(
                        (
                            sign * (0.036 + 0.005 * v) * math.sin(math.pi * t),
                            -0.005 - 0.012 * math.sin(math.tau * t) + 0.005 * math.sin(math.pi * v),
                            (0.021 + 0.012 * sign + 0.015 * math.sin(math.pi * (v - 0.5)))
                            * math.sin(math.pi * t),
                        )
                    )

                detail.sheet(samples(0, 1, 29), samples(0, 1, 10), bow, (0, -1, 0), self.silk)
                detail.hose([bow(t, 0.88) for t in samples(0, 1, 31)], 0.00066, self.pearl, 5)
            detail.oval(knot + Vector((0, -0.009, 0.002)), (0.012, 0.009, 0.013), self.silk)
            for i in range(148):
                a = rng.uniform(-1.67, 1.67)
                p = Vector(band(a, 0.03))
                r = rng.uniform(0.002, 0.006)
                path = [
                    p + Vector((r * math.sin(t), 0.006 + r * math.cos(t), r * (0.49 - 0.073 * t)))
                    for t in samples(0, 16, 19)
                ]
                strokes.append((path, [0.0011] * (len(path) - 1) + [0.0002], rng.choice([0, 0, 1])))
        else:
            # Front part, fringe, and layers following the sides of the skull.
            june = name == "June"
            handed = 1 if june else -1
            for sign in (-1, 1):

                def wavefront(t, u):
                    sweep = sign == handed
                    a = Vector(
                        (
                            -0.017 * handed * (1 - 0.52 * u),
                            y - 0.026 + 0.085 * u * u,
                            z + 0.062 + (0.06 if june else 0.078) * math.sin(u * 1.53),
                        )
                    )
                    b = Vector(
                        (
                            sign * (0.037 + 0.012 * u),
                            y - 0.058 + 0.101 * u * u,
                            z + (0.021 if sweep else 0.061) + 0.080 * u,
                        )
                    )
                    c = Vector((sign * (0.085 + 0.023 * u), y - 0.005 + 0.036 * u, z + 0.076 + 0.007 * u))
                    d = Vector((sign * (0.073 + 0.011 * u), base_y - 0.028 + u * 0.043, z + 0.006 - 0.024 * u))
                    if not sweep:
                        b.x = sign * (0.061 + 0.003 * u)
                        b.y += 0.024
                    return a * (1 - t) ** 3 + b * 3 * t * (1 - t) ** 2 + c * 3 * t * t * (1 - t) + d * t**3

                crown.sheet(samples(0, 1, 38), samples(0, 1, 25), wavefront, (0, -1, 0), self.hair[0])

                # Roll the free edge back under the hair and into the scalp at the temples.
                def roots(t, u):
                    lip = wavefront(t, 0)
                    inward = Vector((lip.x * 0.71, lip.y + 0.047, lip.z - 0.016))
                    return lip.lerp(inward, u) + Vector((0, -0.003, -0.006)) * math.sin(math.pi * u)

                crown.sheet(samples(0, 1, 38), samples(0, 1, 9), roots, (0, -1, -1), self.hair[0])
                if june and sign != handed:
                    crown.oval((sign * 0.064, y + 0.052, z + 0.048), (0.023, 0.054, 0.049), self.hair[0], 17, 24)
                for i in range(20):
                    u = i / 19
                    length = (0.043 if june else 0.173) + u * (0.027 if june else 0.093)
                    d = wavefront(1, u)
                    for strand in range(8):
                        delta = Vector(
                            (rng.uniform(-0.003, 0.003), rng.uniform(-0.006, 0.001), rng.uniform(-0.002, 0.003))
                        )
                        points = []
                        for t in samples(0, 1, 17):
                            pos = wavefront(t, u)
                            points.append(pos + delta * (math.sin(t * math.pi) * 0.8 + 0.63))
                        for t in samples(0, 1, 13)[1:]:
                            ph = math.tau * t
                            wave = 0.009 * math.sin(ph * 1.5 + u * 2) * t
                            dy = (
                                t * (0.103 - 0.045 * u)
                                if june
                                else t * (0.087 - 0.061 * u) + 0.015 * math.sin(ph)
                            )
                            points.append(
                                d
                                + delta * 0.63
                                + Vector((sign * (wave - (0.036 if june else 0.017) * t), dy, -length * t))
                            )
                        width = rng.uniform(0.0007, 0.00175) if strand else 0.003
                        radii = [
                            width * (0.22 + 0.78 * math.sin(math.pi * j / len(points)) ** 0.54)
                            for j in range(len(points))
                        ]
                        radii[-1] = 0.00013
                        strokes.append((points, radii, rng.choice([0, 0, 1, 1, 1, 2])))
            # Brass clip on the shorter side.
            for dy in (0, 0.009):
                detail.hose(
                    [
                        (-handed * (0.077 + 0.017 * t), y + 0.018 + t * 0.029, z + 0.075 + dy - 0.024 * t)
                        for t in samples(0, 1, 11)
                    ],
                    0.0016,
                    self.gold,
                    8,
                )
            if june:
                crown.oval((0, base_y + 0.092, z + 0.003), (0.058, 0.055, 0.052), self.hair[1], 16, 31)
                for i in range(19):
                    a = math.tau * i / 19
                    points = [
                        Vector(
                            (
                                0.064 * math.sin(t) * math.cos(a + 0.45 * t),
                                base_y + 0.087 - 0.058 * math.cos(t),
                                z + 0.008 + 0.057 * math.sin(t) * math.sin(a + 0.45 * t),
                            )
                        )
                        for t in samples(0, math.pi, 16)
                    ]
                    strokes.append((points, [0.0031] * len(points), i % 3))
        for s in (-1, 1):
            origin = (0.073 * s, base_y + 0.003, z - 0.049)
            detail.oval(origin, (0.005, 0.005, 0.005), self.gold, 8, 16)
            if name == "Nora":
                detail.hose(
                    [
                        (
                            s * (0.075 + 0.012 * math.sin(a)),
                            base_y - 0.002 + 0.004 * math.sin(a),
                            z - 0.066 + 0.018 * math.cos(a),
                        )
                        for a in arc(39)
                    ],
                    0.00134,
                    self.gold,
                    8,
                )
            else:
                detail.oval((s * 0.076, base_y - 0.001, z - 0.056), (0.005, 0.006, 0.007), self.pearl, 9, 18)
        self.attach(crown, "head")
        self.attach(detail, "head")
        self.curls(strokes)

    def dress(self):
        name = self.name
        coat = self.parts[
            {
                "Nora": "fitted-coffeehouse-shirt",
                "June": "cropped-olive-field-jacket",
                "Tess": "paneled-theater-dress-bodice",
            }[name]
        ]
        cloth = coat.data.materials[0]
        cloth["antFabricSheen"] = 0.366
        cloth["antDiffuseWrap"] = 0.074
        refine_quads(coat)
        if name == "Tess":
            refine_quads(self.parts["merlot-swing-skirt"])
        body = Surface(coat)
        neck = self.rig.data.bones["neck_01"].head_local.z
        ribbon = Shell("Tailored lapels and seams", self.id + ".tailoring", 0.225)
        edging = self.mat(
            "Woven braid",
            {"June": (0.226, 0.278, 0.135), "Nora": (0.059, 0.193, 0.172), "Tess": (0.127, 0.013, 0.034)}[name],
            0.741,
        )
        edging["antFabricSheen"] = 0.41
        collar = self.pearl if name == "Nora" else edging
        spine = self.parts["skin"]
        front = Surface(spine)

        def fabric(x, z, offset=0.005):
            try:
                return body.front(x, z, offset)
            except ValueError:
                return front.front(x, z, offset)

        def edge(s, t, v):
            x = s * ((0.047 - 0.041 * t) + v * (0.039 + 0.014 * t))
            z = neck - 0.028 - 0.127 * t + 0.034 * v * t - 0.008 * v
            pt = fabric(x, z)
            pt.y -= 0.006 + 0.006 * math.sin(math.pi * v)
            return pt

        for s in (-1, 1):
            ribbon.sheet(samples(0, 1, 12), samples(0, 1, 18), lambda v, t: edge(s, t, v), (0, -1, 0), collar)
            for v in (0.04, 0.951):
                ribbon.hose(
                    [edge(s, t, v) for t in samples(0, 1, 30)],
                    0.00183,
                    self.gold if name == "Tess" else self.silk,
                    7,
                )
            for i in range(14):
                ribbon.hose(
                    [edge(s, t, 0.847) for t in (0.045 + 0.064 * i, 0.084 + 0.064 * i)], 0.00067, self.pearl, 5
                )
        for i in range(4):
            z = neck - 0.168 - 0.051 * i
            pt = fabric(0, z, 0.0056)
            ribbon.roll(pt, (0, -1, 0), [(0, 0.008), (0.003, 0.008), (0.005, 0.006)], self.gold, 20, True)
            ribbon.roll(pt, (0, -1, 0), [(0.004, 0.004), (0.006, 0.004)], edging, 16, True)
        if name == "June":
            for side in (-1, 1):

                def strap(t, v):
                    x = side * (0.117 - 0.038 * t + 0.026 * v)
                    pt = fabric(x, neck - 0.039 - 0.345 * t, 0.014)
                    pt.y -= 0.009 * math.sin(math.pi * t)
                    return pt

                ribbon.sheet(samples(0, 1, 48), samples(0, 1, 7), strap, (0, -1, 0), self.silk)
                for v in (0.071, 0.93):
                    ribbon.hose([strap(t, v) for t in samples(0, 1, 60)], 0.0013, self.pearl, 6)
                for t in (0.277, 0.343):
                    ribbon.hose([strap(t, v) for v in samples(0, 1, 9)], 0.002, self.gold, 8)
        self.attach(ribbon, body.weights_at)
        jewel = Shell("Neckline and jewellery", self.id + ".jewel", 0.2)
        if name == "Tess":
            necklace = []
            for t in samples(-1, 1, 30):
                x = t * 0.064
                z = neck + 0.012 - 0.072 * (1 - t * t)
                hits = []
                for surf in (body, front):
                    try:
                        hits.append(surf.front(x, z, 0.006))
                    except ValueError:
                        pass
                if hits:
                    necklace.append(min(hits, key=lambda p: p.y))
            if len(necklace) > 2:
                jewel.hose(necklace, 0.00135, self.gold, 6)
                for p in necklace[::2]:
                    jewel.oval(p, (0.004, 0.004, 0.004), self.pearl, 7, 13)
                c = necklace[len(necklace) // 2]
                jewel.oval(c + Vector((0, -0.004, -0.011)), (0.007, 0.005, 0.011), self.gold, 8, 16)
                jewel.oval(c + Vector((0, -0.009, -0.011)), (0.005, 0.003, 0.009), self.velvet, 8, 16)
        elif name == "Nora":
            c = fabric(-0.002, neck - 0.129, 0.024)
            for s in (-1, 1):
                jewel.oval(c + Vector((0.017 * s, 0, 0.005)), (0.021, 0.008, 0.013), self.silk, 10, 23)
            jewel.oval(c + Vector((0, -0.005, 0)), (0.009, 0.008, 0.012), self.velvet, 10, 18)
        self.attach(jewel, body.weights_at)
