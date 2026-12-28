"""Run inside Blender to publish the open .blend through AntImport."""

import argparse
from contextlib import contextmanager, nullcontext
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import uuid

import bpy
import addon_utils


def file_hash(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


@contextmanager
def export_lock(output):
    # Two Blender processes may target the same stable GLB before AntImport has opened it.
    # The OS releases this lock on process exit, including crashes.
    lock_path = output.with_suffix(output.suffix + ".lock")
    with lock_path.open("a+b") as lock:
        if lock.tell() == 0:
            lock.write(b"\0")
            lock.flush()
        lock.seek(0)
        try:
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as error:
            raise RuntimeError(f"Another Blender export is using {output}") from error
        yield


@contextmanager
def tangent_topology(objects, apply_modifiers):
    # Blender's tangent calculation accepts triangles/quads. Bevel and text authoring
    # often produces n-gons; triangulate only the evaluated static export, preserving the .blend.
    added = []
    try:
        if apply_modifiers:
            for obj in objects:
                if obj.type == "MESH" and not obj.find_armature():
                    modifier = obj.modifiers.new("Ant export triangulation", "TRIANGULATE")
                    modifier.min_vertices = 5
                    if hasattr(modifier, "keep_custom_normals"):
                        modifier.keep_custom_normals = True
                    added.append((obj, modifier))
        yield
    finally:
        for obj, modifier in added:
            obj.modifiers.remove(modifier)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True, help="Stable intermediate .glb path")
    parser.add_argument("--importer", type=Path)
    parser.add_argument("--destination", type=Path, help="Ant native asset group")
    parser.add_argument("--asset-prefix")
    parser.add_argument("--glb-only", action="store_true", help="Write the same GLB for inspection before native import")
    parser.add_argument("--collection", help="Export the objects in this Blender collection and its children")
    parser.add_argument("--apply-modifiers", action="store_true", help="Evaluate mesh modifiers for a static asset")
    parser.add_argument("--map", type=Path, help="Optional AntImport identity mapping")
    parser.add_argument("--identity-seed", type=Path, help="Optional AntImport identity seed")
    parser.add_argument("--report", type=Path, help="Write the JSON receipt as well as printing it")
    parser.add_argument("--expected-source-sha256", help="Digest of the saved .blend before Blender was launched")
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    source = Path(bpy.data.filepath)
    output = args.output.resolve()
    destination = args.destination.resolve() if args.destination else None
    importer = args.importer.resolve() if args.importer else None
    if not source.is_file():
        raise ValueError("An open saved .blend file is required")
    if not args.glb_only and (not destination or not importer or not importer.is_file() or not args.asset_prefix):
        raise ValueError("Native import requires --importer, --destination and --asset-prefix")
    if args.glb_only and (destination or importer or args.asset_prefix or args.map or args.identity_seed):
        raise ValueError("--glb-only takes no native import arguments")
    if output.suffix.lower() != ".glb" or (destination and output.is_relative_to(destination)):
        raise ValueError("Choose a .glb output outside the native asset group")
    seed = args.identity_seed.resolve() if args.identity_seed else None
    if seed == output:
        raise ValueError("Choose a GLB output separate from the identity seed")
    if args.report and (args.report.resolve() in {source.resolve(), output, importer, seed}
                        or (destination and args.report.resolve().is_relative_to(destination))):
        raise ValueError("Choose a separate report file outside the native asset group")
    if not args.collection:
        default_collection = bpy.context.scene.collection.children.get("Export")
        if default_collection and default_collection.get("antMergeSkin"):
            args.collection = default_collection.name
    if args.collection:
        collection = bpy.data.collections.get(args.collection)
        if collection is None:
            raise ValueError(f"Unknown Blender collection: {args.collection}")
        export_objects = list(collection.all_objects)
        if not any(obj.type == "MESH" for obj in export_objects):
            raise ValueError(f"No meshes in collection: {args.collection}")
        bpy.ops.object.select_all(action="DESELECT")
        for obj in export_objects:
            if obj.name not in bpy.context.view_layer.objects:
                raise ValueError(f"Object is excluded from the active view layer: {obj.name}")
            obj.select_set(True)
            if not obj.select_get():
                raise ValueError(f"Object cannot be selected for export: {obj.name}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with export_lock(output):
        publish(args, source, output, destination, importer)


def publish(args, source, output, destination, importer):
    source_hash = file_hash(source)
    if args.expected_source_sha256 and args.expected_source_sha256.lower() != source_hash:
        raise RuntimeError(f"Source .blend changed before export: {source}")
    pending = output.with_name(f".{output.stem}-{uuid.uuid4().hex}.glb")
    tangent_report = {}
    try:
        script_directory = str(Path(__file__).resolve().parent)
        sys.path.insert(0, script_directory)
        was_enabled = False
        blend_skin = None
        try:
            from AntSkinMerge import ANIMATION_OPTIONS, merge_settings, merged_selection

            was_enabled = addon_utils.check("AntGltfExtras")[1]
            if not was_enabled and addon_utils.enable("AntGltfExtras", default_set=True) is None:
                raise RuntimeError("Could not register the Ant glTF image metadata hook")
            collection = bpy.data.collections.get(args.collection) if args.collection else None
            blend_skin = merge_settings(collection)
            if blend_skin and args.apply_modifiers:
                raise ValueError("Bake mesh modifiers before antMergeSkin export and omit --apply-modifiers")
            objects = bpy.context.selected_objects if args.collection else bpy.context.view_layer.objects
            selection = merged_selection(collection, blend_skin) if blend_skin else nullcontext(objects)
            with selection as objects, tangent_topology(objects, args.apply_modifiers):
                status = bpy.ops.export_scene.gltf(
                    filepath=str(pending), export_format="GLB", use_selection=bool(args.collection),
                    export_extras=True, export_yup=True, export_tangents=True, export_cameras=False,
                    export_lights=False, export_apply=args.apply_modifiers,
                    **(ANIMATION_OPTIONS if blend_skin else {}),
                )
        finally:
            if not was_enabled:
                addon_utils.disable("AntGltfExtras", default_set=True)
            sys.path.remove(script_directory)
        if "FINISHED" not in status or not pending.is_file():
            raise RuntimeError(f"Blender glTF export returned {status}")
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        try:
            from AntTangentFrames import complete_frames
            tangent_report = complete_frames(pending)
        finally:
            sys.path.pop(0)
        if file_hash(source) != source_hash:
            raise RuntimeError(f"Source .blend changed during export: {source}")
        os.replace(pending, output)
    finally:
        pending.unlink(missing_ok=True)
    receipt = {"Blender": bpy.app.version_string, "Source": str(source), "SourceSHA256": source_hash,
               "GLB": str(output), "GLBSHA256": file_hash(output), "Collection": args.collection,
               "ApplyModifiers": args.apply_modifiers, "TangentFrames": tangent_report}
    if blend_skin:
        receipt["MergedSkinAntId"] = blend_skin[0]
    if not args.glb_only:
        command = [str(importer), "--source", str(output), "--destination", str(destination),
                   "--asset-prefix", args.asset_prefix]
        if args.map:
            command.extend(["--map", str(args.map.resolve())])
        if args.identity_seed:
            command.extend(["--identity-seed", str(args.identity_seed.resolve())])
        result = subprocess.run(command, capture_output=True, encoding="utf-8")
        try:
            native = json.loads(result.stdout)
        except ValueError as error:
            raise RuntimeError(f"AntImport exited {result.returncode}: {result.stderr or result.stdout}") from error
        receipt["Import"] = native
    encoded = json.dumps(receipt, ensure_ascii=False)
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        pending_report = args.report.with_name(f".{args.report.name}-{uuid.uuid4().hex}.tmp")
        try:
            pending_report.write_text(encoded + "\n", encoding="utf-8")
            os.replace(pending_report, args.report)
        finally:
            pending_report.unlink(missing_ok=True)
    print("AntBlenderResult " + encoded, flush=True)
    if not args.glb_only and (result.returncode or not native.get("Published")):
        raise RuntimeError(f"AntImport: {native.get('Error', result.stderr)}")


if __name__ == "__main__":
    main()
