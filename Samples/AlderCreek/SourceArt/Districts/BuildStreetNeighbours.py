"""Build the editable south Main Street block and optional assembled Cycles views."""

import argparse
import json
import math
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, Vector

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent)]
from BuildDistricts import check_route, inspect_export
from DistrictGeometry import collection
from PublicRealm import CINEMA_TO_DINER_ROUTE, PRINTWORKS_TO_CINEMA_ROUTE
from StreetNeighbours import build
from TownGeometry import camera
from TownMaterials import Palette


def setup_preview(scene, studio, samples, threads):
    scene.world = bpy.data.worlds.new("Main Street foothill sky")
    if scene.world.node_tree is None:
        scene.world.use_nodes = True
    sky = scene.world.node_tree.nodes.get("Background")
    sky.inputs["Color"].default_value = (.54, .64, .80, 1.0)
    sky.inputs["Strength"].default_value = .59
    light = bpy.data.lights.new("Afternoon street sun", "SUN")
    light.energy, light.angle, light.color = 2.85, math.radians(4.9), (1.0, .88, .74)
    sun = bpy.data.objects.new(light.name, light)
    sun.rotation_euler = Vector((.46, -.68, -.79)).to_track_quat("-Z", "Y").to_euler()
    studio.objects.link(sun)
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = samples
    scene.cycles.use_denoising = True
    scene.render.threads_mode, scene.render.threads = "FIXED", threads
    scene.render.resolution_x, scene.render.resolution_y = 1440, 840
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.view_settings.view_transform = "AgX"


def camera_in(studio, view):
    result = camera(*view)
    for owner in tuple(result.users_collection):
        owner.objects.unlink(result)
    studio.objects.link(result)
    return result


def add_town_reference(scene):
    for folder, name, translation, yaw in (
        ("Districts", "PublicRealm", (0,0,0), 0), ("Districts", "Hillside", (30.60,13.0,.84), 0),
        ("Architecture", "Orpheum", (0,-12.45,0), 180), ("Architecture", "Redbird", (14,0,0), 0),
        ("Architecture", "Printworks", (-11,0,0), 0),
    ):
        with bpy.data.libraries.load(str(HERE.parent / folder / (name + ".blend")), link=False) as (source, target):
            if "Export" not in source.collections:
                raise ValueError(f"Missing Export in assembled preview source {name}")
            target.collections = ["Export"]
        view = target.collections[0]
        view.name = "Preview reference " + name
        scene.collection.children.link(view)
        bpy.context.view_layer.update()
        placement = Matrix.Translation(translation) @ Matrix.Rotation(math.radians(yaw), 4, "Z")
        for obj in view.all_objects:
            if obj.parent is None:
                obj.matrix_world = placement @ obj.matrix_world
    bpy.context.view_layer.update()


def check_landmark(scene):
    deps = bpy.context.evaluated_depsgraph_get()
    eye = Vector((-12, -7.5, 1.7))
    target = Vector((-28.6, -13.68, 9.46))
    ray = target - eye
    hit, point, _, _, obj, _ = scene.ray_cast(deps, eye, ray.normalized(), distance=ray.length + .5)
    identity = obj.get("antId", obj.name) if hit else None
    if not identity or not identity.startswith("district.south.water_tower."):
        raise RuntimeError(f"Water tower landmark is occluded from west Main Street by {identity}")
    return {"eye": list(eye), "target": list(target), "firstHit": identity, "hitPoint": list(point)}


def main(args):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = "NONE"
    scene = bpy.context.scene
    scene.name = "StreetNeighbours"
    scene.unit_settings.system, scene.unit_settings.scale_length = "METRIC", 1.0
    export = collection(scene.collection, "Export", (0,0,0))
    Studio = collection(scene.collection, "Author cameras and light, excluded from export")
    contract = build(export, Palette(args.cache))
    setup_preview(scene, Studio, args.samples, args.threads)
    scene.camera = camera_in(Studio, ("South block standalone", (19.0, 4, 7.2), (0,-15.0,3.3), 23))
    bpy.context.view_layer.update()
    parts = inspect_export(export)
    contract["exportedObjects"] = len(parts)
    contract["triangles"] = sum(part["triangles"] for part in parts)
    contract["virtualGeometry"] = {part["id"]: part["triangles"] for part in parts if part["virtualGeometry"]}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.file.pack_all()
    bpy.ops.wm.save_as_mainfile(filepath=str(args.output.resolve()), compress=True)
    args.contract.parent.mkdir(parents=True, exist_ok=True)
    args.contract.write_text(json.dumps(contract, indent=2) + "\n", encoding="utf-8")

    verification = {"blender": bpy.app.version_string, "source": str(args.output.resolve()),
                    "parts": parts, "triangles": contract["triangles"], "virtualGeometry": contract["virtualGeometry"]}
    if args.preview:
        args.preview.mkdir(parents=True, exist_ok=True)
        add_town_reference(scene)
        verification["composedRouteChecks"] = [
            check_route(scene, CINEMA_TO_DINER_ROUTE, "Cinema front to Redbird front with new south shops", .27),
            check_route(scene, PRINTWORKS_TO_CINEMA_ROUTE, "Printworks via west crosswalk to cinema", .27),
        ]
        verification["waterTowerVisibility"] = check_landmark(scene)
        for view in [
            ("south-street-east-approach", (25.4,-5.15,2.84), (1.8,-12.86,3.7), 25),
            ("south-street-west-approach", (-24.3,-4.8,2.93), (-5.1,-12.7,3.65), 27),
            ("south-street-crosswalk", (0.1,1.35,4.86), (0.0,-13.53,3.72), 21),
            ("south-street-aerial", (26.7,12.0,21.2), (-1.0,-13.4,3.3), 25),
        ]:
            scene.camera = camera_in(Studio, view)
            scene.render.filepath = str((args.preview / (view[0] + ".png")).resolve())
            bpy.ops.render.render(write_still=True)
    args.receipt.parent.mkdir(parents=True, exist_ok=True)
    args.receipt.write_text(json.dumps(verification, indent=2) + "\n", encoding="utf-8")
    print("StreetNeighbours " + json.dumps({"parts": len(parts), "triangles": contract["triangles"],
          "route": verification.get("composedRouteChecks"), "landmark": verification.get("waterTowerVisibility")}), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--contract", type=Path, required=True)
    parser.add_argument("--receipt", type=Path, required=True)
    parser.add_argument("--preview", type=Path)
    parser.add_argument("--samples", type=int, default=20)
    parser.add_argument("--threads", type=int, default=8)
    main(parser.parse_args(sys.argv[sys.argv.index("--") + 1:]))
