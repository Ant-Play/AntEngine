"""Ramped warning panels, slotted anchors and thermoplastic striping. All dimensions in metres."""
from math import sin, pi
from random import Random
import bpy
import bmesh
from RoadProfile import road_z, CARRIAGEWAY
from Track import CENTRE, GAUGE
from PublicRealm import CROSSINGS


def landings(kit, materials):
    p = kit.panel("Serrated amber castings", .48)
    amber = materials["Traffic marking oxidized amber"]
    cast = materials["Storm drain cast iron"]
    oxide = materials["Oxidized iron fastener"]
    dark = materials["Storm drain recess"]
    rng = Random(2812)
    panels, studs = 0, 0
    for x in CROSSINGS:
        for lip, direction in ((-3.04, 1), (-9.82, -1)):
            start = len(p.vertices)
            cy = lip + direction * .414
            # A recessed backing, bevelled plate edges and real expansion joints.
            # All parts are built flat and then follow the exact existing ramp.
            kit.sill(p, x, cy, .0001, 2.834, .536, .0034, dark)
            for panel in range(6):
                cx = x + (panel - 2.5) * .47
                kit.sill(p, cx, cy, .0020, .465, .525, .004, cast)
                kit.sill(p, cx, cy, .0039, .451, .512, .0024, amber)
                panels += 1
                for edge in (-1, 1):
                    p.box((cx, cy + edge * .234, .00565), (.358, .0028, .0018), oxide)
                    for side in (-1, 1):
                        sx, sy = cx + edge * .203, cy + side * .232
                        p.turned((sx, sy, .005), [(.010, -.0005), (.010, .0006), (.008, .0012)], dark, 12)
                        p.turned((sx, sy, .0057), [(.0068, 0), (.0068, .0007), (.0054, .001)], oxide, 12)
                        mark = len(p.vertices)
                        p.box((0, 0, .00688), (.009, .0016, .0005), dark)
                        p.pose(mark, sx, sy, 0, rng.uniform(0, pi))
                for row in range(7):
                    for column in range(7):
                        cx1 = cx + (column - 3) * .0636
                        cy1 = cy + (row - 3) * .0654
                        # Worn metal is exposed on occasional crowns, without
                        # adding a second coplanar disk on the yellow material.
                        p.turned((cx1, cy1, .005), [(.0146, -.0003), (.0135, .0014),
                                 (.0099, .0056), (.0087, .0063)], amber, 12)
                        if rng.random() < .102:
                            _, smooth, uv = p.styles[-1]
                            if oxide not in p.materials:
                                p.materials.append(oxide)
                            p.styles[-1] = p.materials.index(oxide), smooth, uv
                        studs += 1
            for i in range(start, len(p.vertices)):
                a, b, z = p.vertices[i]
                slope = (b - lip) * direction / .89
                if not 0 < slope < 1 or abs(a - x) >= 1.53 or z > .012:
                    raise ValueError("Warning panel outside ramp")
                p.vertices[i] = (a, b, -.14 + .169 * slope + z)
    kit.finish("district.street.tactile", p, replace=True)
    return dict(plates=panels, studs=studs, anchors=panels * 4)


def remove_markings(obj):
    mesh = bmesh.new()
    mesh.from_mesh(obj.data)
    try:
        old = [f for f in mesh.faces if obj.data.materials[f.material_index].name.startswith("Traffic marking ")]
        if len(old) < 1000:
            raise ValueError("Missing earlier marking geometry")
        preserved = len(mesh.faces) - len(old)
        bmesh.ops.delete(mesh, geom=old, context="FACES")
        if len(mesh.faces) != preserved:
            raise ValueError("Unexpected removal from the grate and repair layer")
        mesh.to_mesh(obj.data)
        obj.data.update()
        return preserved
    finally:
        mesh.free()


def stripe(p, rng, mat, x0, x1, y0, y1, cross):
    # Overlapping chip intervals on the two painted edges have different
    # lengths, depths and slopes. Narrow camera-facing combs look stamped out.
    length, breadth = x1 - x0, y1 - y0
    if length < .002 or breadth < .002:
        return
    worn = .052 if cross else .014
    period = .92
    phases = [rng.random() * 10 for _ in range(4)]
    knots = {0., length}
    damage = [[], []]
    for edge in damage:
        for _ in range(int(9 * length)):
            middle = rng.uniform(0, length)
            span = rng.uniform(.008, .052)
            amp = min(worn, breadth * .19) * rng.uniform(.15, .98)
            edge.append((middle, span, amp))
            knots.update(min(length, max(0, middle + span * v)) for v in (-1, -.37, .23, 1))
    knots.update(length * i / 26 for i in range(1, 26))
    locations = [0.]
    for value in sorted(knots):
        if value > locations[-1] + .002 and value < length - .002:
            locations.append(value)
    locations.append(length)
    def side(d, i):
        chip = max((amp * max(0., 1. - abs(d - mid) / w) for mid, w, amp in damage[i]), default=0.)
        line = .002 + .00096 * sin(d * 61 + phases[i]) + .00053 * sin(d * 17 + phases[i + 2])
        return min(breadth * .22, chip + line)
    def sample(d, u):
        a, b = side(d, 0), side(d, 1)
        y = y0 + a + (breadth - a - b) * u
        return x0 + d, y, road_z(y) + .0019
    def lay(vertices):
        p.panel(vertices, mat, [(x / period, y / period) for x, y, _ in vertices])
    last = [sample(0, v) for v in (0., 1.)]
    for i, d in enumerate(locations[1:], 1):
        pair = [sample(d, v) for v in (0., 1.)]
        corners = [last[0], pair[0], pair[1], last[1]]
        # Expose real asphalt through irregular closed scars, with a continuous
        # outline and without crossing the metal rail channels.
        chance = .11 if cross else .047
        if d - locations[i - 1] > .014 and rng.random() < chance:
            u = rng.uniform(.25, .75)
            v = rng.uniform(.041, .16)
            v0, v1 = locations[i - 1], d
            ring = [sample(v0 + (v1 - v0) * t, h) for t, h in (
                (.14, u - .7 * v), (.83, u - v), (.72, u + .48 * v), (.23, u + v))]
            for j in range(4):
                lay([corners[j], corners[(j + 1) % 4], ring[(j + 1) % 4], ring[j]])
        else:
            lay(corners)
        last = pair


def street(kit):
    m = bpy.data.materials
    proof = landings(kit, m)
    key = "district.street.traffic_paint"
    proof["retainedFaces"] = remove_markings(kit.objects[key])
    p = kit.panel("Worn thermoplastic over crowned asphalt")
    rng = Random(5303)
    rails = [CENTRE + side * GAUGE / 2 for side in (-1, 1)]
    white = m["Traffic marking off-white"]
    amber = m["Traffic marking oxidized amber"]
    for x in CROSSINGS:
        for i in range(14):
            low = -9.65 + i * .49
            high = low + .255
            cuts = [low, high]
            cuts.extend(y for y, _ in CARRIAGEWAY if low < y < high)
            for rail in rails:
                cuts.extend(y for y in (rail - .081, rail + .081) if low < y < high)
            edges = sorted(cuts)
            for a, b in zip(edges, edges[1:]):
                if min(abs(.5 * (a + b) - y) for y in rails) > .08:
                    stripe(p, rng, white, x - 1.34, x + 1.34, a, b, True)
    for x in (-23.5, -18.3, -13, -8.7, -2.5, 2.6, 14.5, 19.7, 24.9, 30.1):
        stripe(p, rng, amber, x - 1.1, x + 1.1, -6.545, -6.475, False)
    for left, right in ((-25., CROSSINGS[0] - 1.53),
                        (CROSSINGS[0] + 1.53, CROSSINGS[1] - 1.53), (CROSSINGS[1] + 1.53, 35.)):
        stripe(p, rng, amber, left, right, -6.405, -6.335, False)
    kit.finish(key, p)
    return dict(proof, crossings=len(CROSSINGS), paintFaces=len(p.faces))
