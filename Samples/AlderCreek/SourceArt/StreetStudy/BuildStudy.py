"""Assemble editable street, counter and planting sets with Blender in background mode."""

import bpy, sys, argparse
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent), str(HERE.parent / "Districts")]
from Surface import Surfaces
from TownGeometry import camera
from TownMaterials import Palette
from Props import Detail


def build(source, work, group):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = "NONE"
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.name = "Silver service | " + group
    col = bpy.data.collections.new("Export")
    scene.collection.children.link(col)
    maps = Surfaces(source, work / "cache/v2")
    detail = Detail(col, Palette(work / "cache/palette"), maps)
    if group == "FountainGoods":
        detail.counter()
        scene.camera = camera("Across the counter", (0.7, 1.0, 1.65), (3.6, 4.55, 1.43), 24)
    elif group == "ShopGoods":
        from Storefront import shops

        shops(detail)
        scene.camera = camera("Across the sidewalk", (-3.397, -6.708, 1.021), (0.06, -4.08, 0.672), 24)
    elif group == "Canopy":
        from Trees import plant

        plant(detail)
        scene.camera = camera("Street trees", (3.3, -11.85, 1.625), (14, 0, 2.10), 23)
    else:
        raise ValueError(group)
    scene.render.engine = "CYCLES"
    scene.world = bpy.data.worlds.new("Late sunshine")
    scene.world.color = (0.24, 0.333, 0.48)
    sun = bpy.data.lights.new("Window light", "SUN")
    sun.energy = 3.71
    sun.angle = 0.029
    obj = bpy.data.objects.new(sun.name, sun)
    scene.collection.objects.link(obj)
    obj.rotation_euler = (0.45, -0.64, -0.14)
    bpy.context.view_layer.update()
    keys = [o["antId"] for o in col.all_objects]
    assert len(keys) == len(set(keys)) and len(keys) > 0
    bpy.data.orphans_purge(do_recursive=True)
    target = work / "finishedV2" / (group + ".blend")
    target.parent.mkdir(exist_ok=True, parents=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(target), compress=True)
    print("Saved", group, len(keys), target.stat().st_size, flush=True)


def rework(group, originals, source, work):
    """Run once on an untouched pre-study blend. The working generation is always separate."""
    from Dress import refine
    from Automobile import aging
    from Surface import Part

    sys.path.insert(0, str(HERE.parents[1]))
    from PrepareArt import ASSETS

    name = group + ".blend"
    original = (originals / ASSETS[group] / name).resolve(strict=True)
    output = (work / "finishedV2" / name).resolve()
    if output == original or original.is_relative_to(work.resolve() / "finishedV2"):
        raise ValueError("A previous output must not become a new input")
    output.parent.mkdir(exist_ok=True, parents=True)
    bpy.ops.wm.open_mainfile(filepath=str(original), load_ui=False, use_scripts=False)

    def save():
        bpy.context.preferences.filepaths.save_version = 0
        bpy.context.preferences.filepaths.file_preview_type = "NONE"
        for obj in bpy.data.collections["Export"].all_objects:
            if obj.type == "MESH" and not obj.data.polygons:
                raise ValueError(obj.name)
        bpy.data.orphans_purge(do_recursive=True)
        bpy.ops.wm.save_as_mainfile(filepath=str(output), compress=True)

    refine(group, bpy.data.collections["Export"], Surfaces(source, work / "cache/v2"))
    save()
    if group != "MainStreet":
        return
    bpy.ops.wm.open_mainfile(filepath=str(output), load_ui=False, use_scripts=False)
    export = bpy.data.collections["Export"]
    items = {o["antId"]: o for o in export.all_objects if o.type == "MESH"}
    aging(items, Surfaces(source, work / "cache/v2"))
    old = items["street.market.produce"]
    tags = Part("Produce | hand lettered prices", "street.market.produce")
    pal = Palette(work / "cache/palette")
    paper = pal.plain("Study price board", (0.575, 0.391, 0.214), 0.77)
    clips = pal.plain("Study bronze clips", (0.293, 0.244, 0.129), 0.46, 0.631)
    for i, x in enumerate((3.418, 4.202, 6.886, 7.654)):
        tags.box((x, -0.663, 0.719), (0.239, 0.017, 0.121), paper)
        for v in (-1, 1):
            tags.tube([(x + v * 0.088, -0.673, 0.757), (x + v * 0.088, -0.678, 0.757)], 0.004, clips, 8)
    ob = tags.finish(bpy.data.collections["Export"])
    old.data = ob.data
    old.name = "Produce | card mounts"
    bpy.data.objects.remove(ob, do_unlink=True)
    save()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--maps", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--originals", type=Path, help="Root of the pre-study SourceArt directory")
    parser.add_argument("groups", nargs="+")
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1 :])
    from Fetch import materialize

    materialize(args.maps)
    for group in args.groups:
        if group in ("FountainGoods", "ShopGoods", "Canopy"):
            build(args.maps, args.work, group)
        elif args.originals:
            rework(group, args.originals, args.maps, args.work)
        else:
            parser.error("Provide --originals for a pre-existing group")
