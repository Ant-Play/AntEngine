"""Signatures of use and manufactured optical assemblies for the touring series."""

import math
from math import cos, sin, pi, tau
import numpy as np
from Surface import png, packed, norm, tile_noise
from CoachSurface import Shell, samples, arc
from CoachPanels import END, flank
from RunningGear import TRACK, Z, AXLES
from RoadProfile import road_z
from MotorCourt import PARKING


def grade(y):
    a, b = road_z(y - TRACK), road_z(y + TRACK)
    return (a + b) * 0.5 - 0.008, (b - a) / (2 * TRACK)


def weather(maps):
    files = [maps.root / ("touring-" + n + ".png") for n in ("lacquer", "normal", "response")]
    if all(f.is_file() for f in files):
        return files
    rng = np.random.default_rng(11891)
    res = 1024
    r = np.arange(res, dtype=np.float32) / res
    x, z = (r[None, :] - 0.5) * 5, r[:, None] * 1.75 - 0.08
    speckle = rng.standard_normal((res, res), dtype=np.float32)
    n = tile_noise(res, 19, 7, rng)
    coarse = tile_noise(res, 77, 24, rng)
    pore = tile_noise(res, 434, 318, rng)
    fine = tile_noise(res, 151, 168, rng)
    micro = tile_noise(res, 189, 23, rng)
    moisture = np.clip(0.76 - 1.62 * (z - 0.116) + 0.078 * n + 0.073 * coarse, 0, 1)
    salt = np.zeros_like(n)
    for wheel in AXLES:
        dx = x - wheel
        dz = z - Z
        radius = np.hypot(dx, dz)
        salt += np.exp(-np.square((radius - 0.449) / 0.087)) * (0.41 + 0.49 * np.clip(-dx * 3, 0, 1))
    splash = np.clip(salt + 0.52 * moisture, 0, 1) * np.clip(0.198 + speckle * 0.432 + fine * 0.245, 0, 1)
    chips = np.clip((pore + 0.57 * coarse + speckle * 0.37 - 1.48) * 4, 0, 1) * np.clip(
        0.215 + salt + 0.4 * moisture, 0, 1
    )
    runs = moisture * np.clip(0.6 * micro + 0.09 * speckle + 0.11 * pore - 0.258, 0, 0.6)
    base = 0.858 + 0.018 * speckle + 0.043 * coarse + 0.031 * n - 0.078 * runs
    c = np.stack([base, base, base], axis=-1)
    c = c * (1 - 0.421 * splash[..., None]) * (1 - 0.48 * chips[..., None])
    rough = (
        0.233
        + 0.044 * pore
        + 0.037 * speckle
        + 0.035 * fine
        + 0.049 * n
        + 0.343 * splash
        + 0.521 * chips
        + 0.249 * runs
        + 0.136 * moisture
    )
    orm = np.stack((1 - 0.272 * chips, rough, 0.321 - 0.244 * splash - 0.092 * moisture), axis=-1)
    h = 0.01 * fine + 0.012 * pore - 0.11 * chips + 0.014 * speckle + 0.022 * splash
    normal = norm(
        np.stack((0.5 + np.roll(h, 1, 1) - h, 0.5 + np.roll(h, 1, 0) - h, np.ones_like(h)), axis=-1), 0.71
    )
    for f, v in zip(files, (c, normal, orm)):
        png(f, packed(v))
    return files


def aging(objects, maps):
    files = weather(maps)
    for name, x, y, sign, paint, truck in PARKING:
        obj = objects["street.auto." + name]
        m = obj.data
        slots = [
            i for i, mat in enumerate(m.materials) if mat.name in ("Lower sill " + name, "Baked lacquer " + name)
        ]
        for i in slots:
            mat = m.materials[i]
            color = tuple(mat.diffuse_color[:3])
            if name == "pear":
                color = (0.022, 0.167, 0.13) if "Baked" in mat.name else (0.014, 0.081, 0.057)
            shader = mat.node_tree.nodes["Principled BSDF"]
            for node in list(mat.node_tree.nodes):
                if node.type not in ("BSDF_PRINCIPLED", "OUTPUT_MATERIAL"):
                    mat.node_tree.nodes.remove(node)
            maps.apply(mat, None, color, True, files)
            shader.inputs["Coat Weight"].default_value = 0.84
            shader.inputs["Coat Roughness"].default_value = 0.152
        # Position the arch weathering in panel coordinates on all four corners.
        z0, slope = grade(y)
        uv = m.uv_layers.active.data
        for f in m.polygons:
            if f.material_index not in slots:
                continue
            for j in f.loop_indices:
                pt = m.vertices[m.loops[j].vertex_index].co
                u, v = (pt.x - x) * sign, (pt.y - y) * sign
                z = pt.z - z0 - slope * (pt.y - y)
                # Blend to a planar chart on horizontal and end panels.
                if abs(f.normal.x) > 0.857:
                    uv[j].uv = (0.5 + v / 6.6, (z + 0.08) / 1.75)
                elif abs(f.normal.z) > 0.842:
                    uv[j].uv = (0.5 + u / 5, 0.737 + v * 0.168)
                else:
                    uv[j].uv = (0.5 + u / 5, (z + 0.08) / 1.75)
        m.update()


def optics(d):
    lens = d.pal.plain("Study outer headlight", (0.297, 0.414, 0.45), 0.084, 0.04, double=True)
    lens["antThinGlass"] = True
    lens.node_tree.nodes["Principled BSDF"].inputs["Alpha"].default_value = 0.265
    lens.diffuse_color = (0.297, 0.414, 0.45, 0.265)
    smoked = d.pal.plain("Study prismatic enamel", (0.294, 0.345, 0.364), 0.131, 0.52)
    glass = d.pal.plain("Study sunlit amber", (0.584, 0.124, 0.009), 0.153, 0.28)
    glass.node_tree.nodes["Principled BSDF"].inputs["Coat Weight"].default_value = 0.79
    for name, x, y, sign, color, truck in PARKING:
        p = Shell("Touring | reflector flutes, clasps and lugs " + name, "silver.motors." + name, 0.293)
        for side in (-1, 1):
            c = (END, side * 0.632, 0.736)

            # Three physically separate rings, a fluted dish and small bulb shield.
            def bezel(offsets, mat, n=64):
                p.roll(c, (1, 0, 0), [(h * 0.132, r * 0.132) for h, r in offsets], mat, n)

            bezel([(0.292, 0.931), (0.378, 0.931), (0.397, 0.894), (0.403, 0.872)], d.chrome)
            bezel([(0.373, 0.891), (0.395, 0.875), (0.393, 0.808)], d.dark)
            bezel([(0.383, 0.858), (0.407, 0.846), (0.405, 0.808), (0.4, 0.788)], d.aluminum)
            for k in range(32):
                mid = tau * k / 32
                t0 = mid - tau / 64
                t1 = mid + tau / 64

                def optical(a, r):
                    step = 0.382 + 0.106 * r * r + 0.012 * math.cos(a * 32)
                    return (END + 0.132 * step, c[1] + 0.132 * r * cos(a), c[2] + 0.132 * r * sin(a))

                p.sheet(
                    samples(t0, t1, 3),
                    samples(0.082, 0.816, 5),
                    optical,
                    (1, 0, 0),
                    d.chrome if k % 3 else smoked,
                )
            p.roll(c, (1, 0, 0), [(0.053, 0.016), (0.064, 0.014), (0.070, 0.008)], d.aluminum, 22, True)
            p.roll(c, (1, 0, 0), [(0.068, 0.008), (0.071, 0.007)], d.milk, 20, True)
            for k in range(4):
                a = k * pi / 2 + 0.48
                p.roll(
                    (END + 0.044, c[1] + 0.13 * cos(a), c[2] + 0.13 * sin(a)),
                    (1, 0, 0),
                    [(0, 0.004), (0.002, 0.005), (0.004, 0.003)],
                    d.chrome,
                    8,
                    True,
                )
            for j in range(-8, 9):
                yy = j * 0.01157
                length = math.sqrt(0.107**2 - yy**2)
                p.hose(
                    [
                        (END + 0.065 - 0.72 * (yy**2 + t * t), c[1] + yy, c[2] + t)
                        for t in samples(-length, length, 11)
                    ],
                    0.00129,
                    smoked,
                    5,
                )
            bezel(
                [(0.41, 0.862), (0.471, 0.767), (0.516, 0.62), (0.554, 0.472), (0.58, 0.26), (0.599, 0.046)],
                lens,
                64,
            )
            for r in (0.047, 0.031, 0.019):
                p.hose(
                    [(END + 0.04 - 0.153 * r, side * 0.66 + r * cos(a), 0.51 + r * sin(a)) for a in arc(42)],
                    0.00165,
                    d.brass,
                    6,
                )
            for t in range(-4, 5):
                dx = t * 0.007
                h = math.sqrt(0.036**2 - dx**2)
                p.hose(
                    [(END + 0.042, side * 0.66 + dx, 0.51 - h), (END + 0.042, side * 0.66 + dx, 0.51 + h)],
                    0.0012,
                    glass,
                    5,
                )
            # Die-cast script bars on front flanks and flush fuel cap at rear.
            for i in range(3):
                u = 1.929 - i * 0.064
                p.hose(
                    [
                        (u - v * 0.23, side * (flank(u - v * 0.23, 0.596 + v) + 0.009), 0.596 + v)
                        for v in samples(0, 0.147, 9)
                    ],
                    0.007,
                    d.chrome,
                    9,
                )
            if side < 0 or truck:
                u, z = -1.902, 0.758
                p.roll(
                    (u, side * flank(u, z), z),
                    (0, side, 0),
                    [(-0.009, 0.082), (0.013, 0.082), (0.017, 0.076)],
                    d.dark,
                    48,
                    True,
                )
                p.roll(
                    (u, side * flank(u, z), z),
                    (0, side, 0),
                    [(0.013, 0.074), (0.021, 0.072), (0.025, 0.061)],
                    d.chrome,
                    48,
                    True,
                )
            for axle in AXLES:
                for k in range(46):
                    a = k * tau / 46
                    p.hose(
                        [(axle + r * cos(a), side * (TRACK + 0.107), Z + r * sin(a)) for r in (0.303, 0.313)],
                        0.0012,
                        d.dark,
                        4,
                    )
                p.roll(
                    (axle + 0.147, side * (TRACK + 0.122), Z - 0.049),
                    (0.831, 0.31 * side, -0.722),
                    [(-0.022, 0.006), (0.005, 0.008), (0.008, 0.004)],
                    d.dark,
                    9,
                    True,
                )
        z0, slope = grade(y)
        p.vertices = [(x + sign * u, y + sign * v, z0 + z + slope * sign * v) for u, v, z in p.vertices]
        p.finish(d.col)
