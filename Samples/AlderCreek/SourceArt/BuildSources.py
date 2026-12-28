"""Run with Blender in background. Rebuild a single editable source and its Cycles contact view."""

import argparse
import json
import math
from pathlib import Path
import sys

import bpy
from mathutils import Vector

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from TownGeometry import Part, area, camera
from TownMaterials import Palette
import Cinema
import Diner
import Printworks
import EntryDoor
import Illustrations


def street_lamp(export, palette, source):
    if source is None:
        raise ValueError("StreetLamp requires --lamp pointing at the CC0 glTF")
    bpy.ops.import_scene.gltf(filepath=str(source))
    objects = [o for o in bpy.context.selected_objects if o.type == "MESH"]
    if len(objects) != 1:
        raise ValueError("Expected one mesh in the pinned lantern source")
    lamp = objects[0]
    for parent in list(lamp.users_collection):
        parent.objects.unlink(lamp)
    export.objects.link(lamp)
    lamp.name = "Ornate cast wall lantern"
    lamp["antId"] = "polyhaven.street_lamp_02"
    lamp["antVirtualGeometry"] = True
    for slot in lamp.material_slots:
        source_mat = slot.material
        if source_mat.name.endswith("_glass"):
            # The housing on this street uses period opal glazing. The original clear-glass
            # material is retained in the editable file alongside the adapted engine material.
            source_mat.use_fake_user = True
            slot.material = palette.plain("Frosted lantern glass", (.78, .65, .40), .38, .04, (.38, .27, .12), double=True)
        elif source_mat.name.endswith("_bulb"):
            source_mat.use_fake_user = True
            slot.material = palette.plain("Lantern filament", (.98, .76, .43), .33, 0, (.91, .62, .31))
        else:
            source_mat["antId"] = "polyhaven.street_lamp_02.iron"
            for node in source_mat.node_tree.nodes:
                if node.type == "TEX_IMAGE" and node.image:
                    node.image["antId"] = "polyhaven." + Path(node.image.filepath).stem
                    node.image["antVirtualTexture"] = True
    bounds = [lamp.matrix_world @ Vector(c) for c in lamp.bound_box]
    center = sum(bounds, Vector()) / 8
    extent = max((p - center).length for p in bounds)
    return tuple(center + Vector((1.75, -2.1, .82)) * extent), tuple(center), 42


def build(arguments):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1
    export = bpy.data.collections.new("Export")
    scene.collection.children.link(export)
    palette = Palette(arguments.cache)
    artwork = HERE / "Artwork"
    artwork.mkdir(exist_ok=True)
    for stem, draw in (("FoothillLimited", Illustrations.foothills), ("LongWayWest", Illustrations.westward)):
        if arguments.redraw_prints or not (artwork / (stem + ".png")).is_file():
            draw(artwork)
    if arguments.asset == "Orpheum":
        Cinema.build(export, palette)
        view = (8.3, -19.2, 6.0), (0, .05, 4.02), 39
    elif arguments.asset == "Redbird":
        Diner.build(export, palette)
        view = (-.03, -.45, 1.72), (-1.38, 4.32, 1.22), 22
    elif arguments.asset == "Printworks":
        Printworks.build(export, palette)
        view = (-5.3, -12.9, 3.05), (0, 0, 2.55), 36
    elif arguments.asset == "EntryDoor":
        EntryDoor.build(export, palette)
        view = (2.40, -3.30, 1.72), (.70, 0, 1.11), 42
    elif arguments.asset == "GuestBook":
        EntryDoor.guest_book(export, palette)
        view = (1.25, -1.62, 1.42), (0, 0, .75), 42
    else:
        view = street_lamp(export, palette, arguments.lamp)
    stage = bpy.data.collections.new("Studio | excluded from export")
    scene.collection.children.link(stage)
    if arguments.asset != "StreetLamp":
        ground = Part("Studio pavement", "studio.pavement")
        ground.box((0, .3, -.27), (140, 140, .33), palette.plain("Studio concrete", (.37, .36, .32), .84))
        ground.finish(stage)
    scene.world = bpy.data.worlds.new("Foothill daylight")
    scene.world.use_nodes = True
    tree = scene.world.node_tree
    background = tree.nodes.get("Background")
    background.inputs["Color"].default_value = (.54, .66, .82, 1)
    background.inputs["Strength"].default_value = .58
    sun = bpy.data.lights.new("Afternoon sun", "SUN")
    sun.angle, sun.energy, sun.color = math.radians(4), 3.1, (1, .85, .68)
    sunlight = bpy.data.objects.new("Afternoon sun", sun)
    stage.objects.link(sunlight)
    sunlight.rotation_euler = Vector((.60, .78, -.95)).to_track_quat("-Z", "Y").to_euler()
    if arguments.asset == "Redbird":
        for y in (1.65, 4.10, 6.60):
            area("Milk glass booth practical", (-3.77, y, 2.47), (-3.77, y, .75), 42, .39, (1, .78, .57))
            area("Counter practical", (2.17, y, 2.47), (2.17, y, .80), 55, .39, (1, .80, .64))
        area("Front window daylight", (0, -1.18, 2.10), (0, 4.3, 1.16), 550, 4.2, (.83, .90, 1))
    scene.camera = camera("Author view", *view)
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = arguments.samples
    scene.cycles.use_denoising = True
    scene.render.resolution_x, scene.render.resolution_y, scene.render.resolution_percentage = 1280, 800, 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.film_transparent = False
    scene.view_settings.view_transform = "AgX"
    scene.render.threads_mode = "FIXED"
    scene.render.threads = arguments.threads
    bpy.context.view_layer.update()
    deps = bpy.context.evaluated_depsgraph_get()
    parts = []
    for obj in export.all_objects:
        evaluated = obj.evaluated_get(deps)
        mesh = evaluated.to_mesh()
        if not mesh:
            continue
        mesh.calc_loop_triangles()
        parts.append({"Key": obj["antId"], "Name": obj.name, "Triangles": len(mesh.loop_triangles),
                      "Materials": [m.name for m in mesh.materials if m]})
        evaluated.to_mesh_clear()
    receipt = {"Source": arguments.asset, "Units": "meters", "Up": "Z", "Front": "-Y", "Blender": bpy.app.version_string,
             "Parts": parts, "Triangles": sum(p["Triangles"] for p in parts)}
    arguments.output.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.file.pack_all()
    bpy.ops.wm.save_as_mainfile(filepath=str(arguments.output.resolve()), compress=True)
    if arguments.receipt:
        arguments.receipt.parent.mkdir(parents=True, exist_ok=True)
        arguments.receipt.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    if arguments.preview:
        arguments.preview.parent.mkdir(parents=True, exist_ok=True)
        scene.render.filepath = str(arguments.preview.resolve())
        bpy.ops.render.render(write_still=True)
    print("AlderSource " + json.dumps({"Source": arguments.asset, "Parts": len(parts), "Triangles": receipt["Triangles"]}), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--asset", choices=("Orpheum", "Redbird", "Printworks", "StreetLamp", "EntryDoor", "GuestBook"), required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--lamp", type=Path)
    parser.add_argument("--preview", type=Path)
    parser.add_argument("--receipt", type=Path)
    parser.add_argument("--samples", type=int, default=32)
    parser.add_argument("--threads", type=int, default=8)
    parser.add_argument("--redraw-prints", action="store_true")
    build(parser.parse_args(sys.argv[sys.argv.index("--") + 1:]))
