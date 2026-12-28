"""Build editable public and hillside sources with Blender, and verify their authored route."""

import argparse
import json
import math
from pathlib import Path
import sys

import bpy
from mathutils import Vector

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent)]
from DistrictGeometry import collection
from TownGeometry import Part, camera
from TownMaterials import Palette
import Hillside
import PublicRealm


VIEWS = {
    "PublicRealm": [
        ("plaza-crosswalk", (-5.5, -3.0, 7.6), (3.9, -9.2, .45), 30),
        ("service-connection", (23.6, 4.8, 4.4), (25.8, 11.65, .58), 40),
        ("plaza-detail", (1.5, -4.3, 1.76), (5.9, -1.49, 1.16), 39),
    ],
    "Hillside": [
        ("hillside-overview", (-19.5, -13.0, 16.1), (2.54, 15.9, 1.75), 37),
        ("turn-and-houses", (2.16, 8.45, 3.0), (-4.1, 3.48, 1.95), 29),
        ("roof-approach", (9.52, 22.78, 5.36), (9.47, 33.28, 5.63), 31),
        ("roof-return-view", (9.41, 32.84, 6.25), (3.24, 7.21, .28), 36),
        ("reverse-elevations", (5.96, 12.75, 4.28), (-1.73, 5.58, 2.12), 39),
    ],
}


def check_route(scene, route, name, side_distance):
    deps = bpy.context.evaluated_depsgraph_get()
    checked = 0
    max_ground_error = 0
    lowest_ceiling = None
    for a, b in zip(route, route[1:]):
        a, b = Vector(a), Vector(b)
        step = b - a
        sideways = Vector((-step.y, step.x, 0)).normalized()
        length = math.hypot(step.x, step.y)
        if not length:
            raise ValueError(f"Duplicate route knot in {name}")
        for i in range(max(3, math.ceil(length / .16))):
            steps = max(3, math.ceil(length / .16))
            sample = a.lerp(b, (i + .5) / steps)
            for offset in (-side_distance, 0.0, side_distance):
                point = sample + sideways * offset
                hit, ground, normal, _, obj, _ = scene.ray_cast(deps, point + Vector((0, 0, .30)),
                    Vector((0, 0, -1)), distance=.60)
                error = abs(ground.z - point.z) if hit else float("inf")
                tactile_stud = obj and obj.get("antId") == "district.street.tactile" and error <= .025
                paver_joint = obj and obj.get("antId") in {"district.street.plaza", "district.street.cinema_plaza", "district.street.sidewalk"} and error <= .010
                if not hit or error > .035 or (normal.z < .91 and not tactile_stud and not paver_joint):
                    identity = obj.get("antId", obj.name) if obj else "no surface"
                    raise RuntimeError(f"{name} at {tuple(point)} hits {identity}; floor error={error:.4f}")
                max_ground_error = max(max_ground_error, error)
                hit, ceiling, _, _, obj, _ = scene.ray_cast(deps, point + Vector((0, 0, .12)),
                    Vector((0, 0, 1)), distance=2.28)
                if hit:
                    clearance = ceiling.z - point.z
                    lowest_ceiling = clearance if lowest_ceiling is None else min(clearance, lowest_ceiling)
                    if clearance < 2.05:
                        raise RuntimeError(f"{name} clearance {clearance:.3f} obstructed by {obj.name} at {tuple(point)}")
                checked += 1
    return {"path": name, "samples": checked, "offsetMeters": side_distance,
            "maxHeightErrorMeters": max_ground_error, "minOverheadFoundMeters": lowest_ceiling}


def inspect_export(export):
    deps = bpy.context.evaluated_depsgraph_get()
    keys = set()
    parts = []
    for obj in export.all_objects:
        if obj.type not in {"MESH", "FONT"}:
            raise RuntimeError(f"Unsupported export object {obj.name}: {obj.type}")
        identity = obj["antId"]
        if identity in keys:
            raise RuntimeError(f"Duplicate exported identity {identity}")
        keys.add(identity)
        evaluated = obj.evaluated_get(deps)
        mesh = evaluated.to_mesh()
        if mesh is None:
            raise RuntimeError(f"Could not evaluate {obj.name}")
        try:
            mesh.calc_loop_triangles()
            triangles = len(mesh.loop_triangles)
            materials = [m.name for m in mesh.materials if m is not None]
            if not triangles or not materials or (obj.type == "MESH" and not mesh.uv_layers):
                raise RuntimeError(f"Invalid export {obj.name}: triangles={triangles}, materials={materials}")
            bounds = [evaluated.matrix_world @ Vector(corner) for corner in evaluated.bound_box]
            parts.append({"id": identity, "name": obj.name, "collection": obj.users_collection[0].name,
                          "type": obj.type, "triangles": triangles, "materials": materials,
                          "virtualGeometry": bool(obj.get("antVirtualGeometry", False)),
                          "min": [round(min(v[i] for v in bounds), 4) for i in range(3)],
                          "max": [round(max(v[i] for v in bounds), 4) for i in range(3)],
                          "uvLayers": [layer.name for layer in mesh.uv_layers]})
        finally:
            evaluated.to_mesh_clear()
    return parts


def build(args):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = "NONE"
    scene = bpy.context.scene
    scene.name = args.asset
    scene.unit_settings.system, scene.unit_settings.scale_length = "METRIC", 1.0
    export = collection(scene.collection, "Export")
    palette = Palette(args.cache)
    info = (PublicRealm if args.asset == "PublicRealm" else Hillside).build(export, palette)
    for obj in export.all_objects:
        if obj.type == "MESH":
            triangles = obj.modifiers.new("Export tangents on triangles", "TRIANGULATE")
            triangles.quad_method = "FIXED"
    bpy.context.view_layer.update()
    if args.asset == "PublicRealm":
        checks = [check_route(scene, PublicRealm.SERVICE_ROUTE, "Diner door to residential entrance", .22),
                  check_route(scene, PublicRealm.CROSSWALK_ROUTE, "Main Street crosswalk", .36),
                  check_route(scene, PublicRealm.CINEMA_TO_DINER_ROUTE, "Cinema entrance to diner front", .27),
                  check_route(scene, PublicRealm.DINER_SIDE_ROUTE, "Diner east outside return", .67),
                  check_route(scene, PublicRealm.PRINTWORKS_TO_CINEMA_ROUTE, "Printworks west crosswalk to cinema", .27)]
    else:
        checks = [check_route(scene, info["routeCenterline"], "Housing entrance to roof deck", .42)]
    parts = inspect_export(export)

    studio = collection(scene.collection, "Author preview - excluded from Export")
    terrain = Part("Author preview base below route", "studio.base", 5.2)
    terrain.box((4.8, 5.8, -.56), (150, 150, .34), palette.plain("District reference base", (.296, .275, .205), .92))
    terrain.finish(studio)
    scene.world = bpy.data.worlds.new("Alder Creek foothill sky")
    if scene.world.node_tree is None:
        scene.world.use_nodes = True
    background = scene.world.node_tree.nodes.get("Background")
    background.inputs["Color"].default_value = (.54, .65, .83, 1.0)
    background.inputs["Strength"].default_value = .64
    sun = bpy.data.lights.new("Alder Creek afternoon sunlight", "SUN")
    sun.energy, sun.angle, sun.color = 2.9, math.radians(4), (1, .84, .71)
    sun_object = bpy.data.objects.new(sun.name, sun)
    studio.objects.link(sun_object)
    sun_object.rotation_euler = Vector((.61, .50, -.73)).to_track_quat("-Z", "Y").to_euler()
    cameras = {}
    for name, location, target, lens in VIEWS[args.asset]:
        cam = camera(name, location, target, lens)
        for parent in list(cam.users_collection):
            parent.objects.unlink(cam)
        studio.objects.link(cam)
        cameras[name] = cam
    scene.camera = next(iter(cameras.values()))
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = args.samples
    scene.cycles.use_denoising = True
    scene.render.threads_mode = "FIXED"
    scene.render.threads = args.threads
    scene.render.resolution_x = args.width
    scene.render.resolution_y = round(args.width * .625)
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.view_settings.view_transform = "AgX"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.file.pack_all()
    bpy.ops.wm.save_as_mainfile(filepath=str(args.output.resolve()), compress=True)
    receipt = {"source": args.asset, "blender": bpy.app.version_string, "collection": export.name,
               "axesInAnt": "(Y, X, Z)", "parts": parts,
               "meshParts": sum(p["type"] == "MESH" for p in parts),
               "triangles": sum(part["triangles"] for part in parts),
               "routeValidation": checks, **info}
    args.receipt.parent.mkdir(parents=True, exist_ok=True)
    args.receipt.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    if args.contract:
        args.contract.parent.mkdir(parents=True, exist_ok=True)
        contract = {"source": args.asset, "exportCollection": export.name, "axesInAnt": "(Y, X, Z)", **info}
        args.contract.write_text(json.dumps(contract, indent=2) + "\n", encoding="utf-8")
    if args.preview:
        args.preview.mkdir(parents=True, exist_ok=True)
        for name, cam in cameras.items():
            if args.view and name not in args.view:
                continue
            scene.camera = cam
            scene.render.filepath = str((args.preview / f"{name}.png").resolve())
            bpy.ops.render.render(write_still=True)
    print("DistrictSource " + json.dumps({"name": args.asset, "parts": len(parts),
          "triangles": receipt["triangles"], "routeValidation": checks}), flush=True)


if __name__ == "__main__":
    arguments = argparse.ArgumentParser(description=__doc__)
    arguments.add_argument("--asset", choices=tuple(VIEWS), required=True)
    arguments.add_argument("--output", type=Path, required=True)
    arguments.add_argument("--receipt", type=Path, required=True)
    arguments.add_argument("--cache", type=Path, required=True)
    arguments.add_argument("--preview", type=Path)
    arguments.add_argument("--view", action="append")
    arguments.add_argument("--samples", type=int, default=12)
    arguments.add_argument("--threads", type=int, default=8)
    arguments.add_argument("--width", type=int, default=1120)
    arguments.add_argument("--contract", type=Path)
    build(arguments.parse_args(sys.argv[sys.argv.index("--") + 1:]))
