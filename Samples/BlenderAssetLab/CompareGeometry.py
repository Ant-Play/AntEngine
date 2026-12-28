"""Compare evaluated Blender geometry to the native static mesh payloads in an Ant import receipt."""

from collections import Counter
import json
import math
from pathlib import Path
import re
import sys

import bpy
from mathutils.kdtree import KDTree


def native_geometry(path, material_names):
    with path.open(encoding="utf-8") as source:
        assert source.readline().strip() == "ANTMESH 3"
        label, count = source.readline().split()
        assert label == "vertices"
        positions = [tuple(map(float, source.readline().split()[:3])) for _ in range(int(count))]
        label, count = source.readline().split()
        assert label == "indices"
        indices = [int(source.readline()) for _ in range(int(count))]
        label, count = source.readline().split()
        assert label == "sections"
        triangles = Counter()
        for _ in range(int(count)):
            first, length, ref = source.readline().split(maxsplit=2)
            assert int(first) + int(length) <= len(indices) and int(length) % 3 == 0
            asset_id = re.search(r"Id=([a-fA-F0-9-]+),", ref).group(1)
            triangles[material_names[asset_id]] += int(length) // 3
        return [positions[i] for i in set(indices)], triangles


def blender_geometry(obj, depsgraph):
    evaluated = obj.evaluated_get(depsgraph)
    mesh = evaluated.to_mesh()
    try:
        mesh.calc_loop_triangles()
        indices = set()
        triangles = Counter()
        for triangle in mesh.loop_triangles:
            indices.update(triangle.vertices)
            triangles[mesh.materials[triangle.material_index].name] += 1
        positions = []
        for index in indices:
            v = evaluated.matrix_world @ mesh.vertices[index].co
            # Blender Z-up -> glTF Y-up -> Ant +X forward, +Y right, +Z up.
            positions.append((v.y, v.x, v.z))
        return positions, triangles
    finally:
        evaluated.to_mesh_clear()


def maximum_distance(points, reference):
    tree = KDTree(len(reference))
    for i, point in enumerate(reference):
        tree.insert(point, i)
    tree.balance()
    # Exported vertices split at shading seams. Match positions independently of vertex indices.
    return max(math.dist(point, reference[tree.find(point)[1]]) for point in points)


def main():
    receipt, output = map(Path, sys.argv[sys.argv.index("--") + 1:])
    assets = json.loads(receipt.read_text(encoding="utf-8"))["Import"]["Assets"]
    materials = {a["Id"]: a["DisplayName"] for a in assets if a["Type"] == "Material"}
    depsgraph = bpy.context.evaluated_depsgraph_get()
    results = {}
    for asset in assets:
        if asset["Type"] != "StaticMesh":
            continue
        obj = bpy.data.collections["Export"].all_objects[asset["DisplayName"]]
        src, src_materials = blender_geometry(obj, depsgraph)
        dst, dst_materials = native_geometry(Path(asset["File"]), materials)
        assert src_materials == dst_materials, (obj.name, src_materials, dst_materials)
        error = max(maximum_distance(src, dst), maximum_distance(dst, src))
        assert error <= 1.e-5, (obj.name, error)
        results[obj.name] = {"MaximumPositionErrorMeters": error, "TrianglesByMaterial": dict(src_materials)}
    assert results.keys() == {obj.name for obj in bpy.data.collections["Export"].all_objects if obj.type == "MESH"}
    output.write_text(json.dumps(results, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
