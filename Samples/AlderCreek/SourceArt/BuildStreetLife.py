"""Build the permanent streetscape and the two independently streamed interior sets."""

import argparse
import json
from pathlib import Path
import sys

import bpy

SOURCE = Path(__file__).resolve().parent
sys.path[:0] = [str(SOURCE), str(SOURCE / "Districts")]
from DistrictGeometry import collection
from MarketRow import SHOPS, build_shop
from MotorCourt import PARKING, parked_car
from TownGeometry import camera
from TownMaterials import Palette
from ValleyApproach import approaches, mill, roadside


def build_street(export, palette):
    from StreetLife import diner_sign, frontage, planted_edges

    walls = []
    shops = collection(export, "North side | storefronts")
    for i, shop in enumerate(SHOPS):
        build_shop(shops, palette, shop, i)
        walls.append(
            (
                (shop.center, shop.depth / 2, (shop.height - 0.36) / 2),
                (shop.width - 0.025, shop.depth, shop.height + 0.36),
            )
        )
    autos = collection(export, "Curbside | automobiles")
    for spec in PARKING:
        parked_car(autos, palette, spec)
        _, x, y, _, _, pickup = spec
        walls.append(((x, y, 0.48), (4.58, 1.84, 1.202)))
        walls.append(
            ((x + (0.318 * spec[3] if pickup else 0), y, 1.174), (1.30 if pickup else 2.014, 1.552, 0.691))
        )
    fixtures = collection(export, "Sidewalk | fixtures and planting")
    roadside(fixtures, palette, walls)
    frontage(fixtures, palette, walls)
    planted_edges(fixtures, palette)
    diner_sign(fixtures, palette)
    surroundings = collection(export, "Valley approach")
    mill(surroundings, palette, walls)
    approaches(surroundings, palette, walls)
    return walls


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--asset", choices=("MainStreet", "Dressing"), required=True)
    parser.add_argument("--contract", type=Path, help="Write the Main Street collision survey for TownLayout")
    for name in ("cache", "output", "receipt"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1 :])
    if args.contract and args.asset != "MainStreet":
        parser.error("Only MainStreet has a collision survey")
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = "NONE"
    scene = bpy.context.scene
    scene.name = args.asset
    scene.unit_settings.system = "METRIC"
    export = collection(scene.collection, "Export")
    palette = Palette(args.cache)
    if args.asset == "MainStreet":
        walls = build_street(export, palette)
        scene.camera = camera("From the Orpheum", (3.3, -11.85, 1.65), (14, 0, 2.10), 23)
    else:
        from InteriorDetails import redbird, orpheum

        redbird(collection(export, "Redbird | counter service"), palette)
        orpheum(collection(export, "Orpheum | box office"), palette)
        scene.camera = camera("From the counter", (1.1, 0.8, 1.65), (3.5, 4.5, 1.3), 26)
        walls = []
    scene.render.engine = "CYCLES"
    scene.world = bpy.data.worlds.new("Sierra afternoon")
    scene.world.color = (0.21, 0.28, 0.37)
    sun = bpy.data.lights.new("Window sun", "SUN")
    sun.energy = 3.15
    obj = bpy.data.objects.new(sun.name, sun)
    scene.collection.objects.link(obj)
    obj.rotation_euler = (0.58, -0.55, -0.19)
    deps = bpy.context.evaluated_depsgraph_get()
    keys = {}
    for obj in export.all_objects:
        if obj["antId"] in keys:
            raise ValueError(obj["antId"])
        evaluated = obj.evaluated_get(deps)
        mesh = evaluated.to_mesh()
        mesh.calc_loop_triangles()
        keys[obj["antId"]] = len(mesh.loop_triangles)
        evaluated.to_mesh_clear()
    args.receipt.parent.mkdir(parents=True, exist_ok=True)
    args.receipt.write_text(json.dumps({"triangles": keys, "boxes": walls}, indent=2) + "\n", encoding="utf-8")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.file.pack_all()
    bpy.ops.wm.save_as_mainfile(filepath=str(args.output.resolve()), compress=True)
    if args.contract:
        args.contract.parent.mkdir(parents=True, exist_ok=True)
        args.contract.write_text(json.dumps({"boxes": walls}, indent=2) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
