"""Exercise Blender edits, Ant reimport, Cook and D3D12 using an isolated project."""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import uuid
import zlib

from BuildLab import SAMPLE, work_environment, write_json


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def receipt(run, name):
    lines = (run / (name + ".log")).read_text(encoding="utf-8").splitlines()
    return json.loads(next(line.split(" ", 1)[1] for line in reversed(lines) if "Result {" in line))


def imported(run):
    return json.loads((run / "import.json").read_text(encoding="utf-8"))


def asset_ids(run):
    return {item["Key"]: item["Id"] for item in imported(run)["Import"]["Assets"]}


def capture(run):
    with (run / "AntFrame.ppm").open("rb") as image:
        assert image.readline().strip() == b"P6"
        width, height = map(int, image.readline().split())
        assert image.readline().strip() == b"255"
        pixels = image.read()
    stride = width * 3
    assert len(pixels) == stride * height

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    rows = b"".join(b"\0" + pixels[start:start + stride] for start in range(0, len(pixels), stride))
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    (run / "AntFrame.png").write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                                       + chunk(b"IDAT", zlib.compress(rows, 8)) + chunk(b"IEND", b""))
    return pixels


def geometry(glb):
    raw = glb.read_bytes()
    length, = struct.unpack_from("<I", raw, 12)
    doc = json.loads(raw[20:20 + length])
    triangles = {mesh["name"]: sum(doc["accessors"][p["indices"]]["count"] // 3
                                   for p in mesh["primitives"]) for mesh in doc["meshes"]}
    sizes = {}
    for image in doc["images"]:
        view = doc["bufferViews"][image["bufferView"]]
        start = 20 + length + 8 + view.get("byteOffset", 0)
        assert raw[start:start + 8] == b"\x89PNG\r\n\x1a\n"
        sizes[image["name"]] = struct.unpack_from(">II", raw, start + 16)
    return triangles, sizes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--blender", type=Path, required=True)
    parser.add_argument("--tools", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    blender = args.blender.resolve()
    work = args.work.resolve() / ("roundtrip-" + uuid.uuid4().hex[:10])
    work.mkdir(parents=True)
    env = work_environment(work)
    source = SAMPLE / "SourceArt/PressureRegulator.blend"
    source_hash = digest(source)

    def build(blend, frame=True, expect_success=True):
        existing = set(work.glob("run-*"))
        cmd = [sys.executable, "-B", str(SAMPLE / "BuildLab.py"), "--blend", str(blend),
               "--blender", str(blender), "--tools", str(args.tools.resolve()), "--work", str(work)]
        if frame:
            cmd.append("--capture")
        result = subprocess.run(cmd, capture_output=True, cwd=work, env=env)
        if (result.returncode == 0) != expect_success:
            raise RuntimeError(result.stderr.decode("utf-8", errors="replace") or "Unexpected success")
        run, = set(work.glob("run-*")) - existing
        return run

    def edited_source(name, change):
        target = work / (name + ".blend")
        expressions = [
            "import bpy", "material = bpy.data.materials['Vermilion enamel']", change,
            "bpy.context.preferences.filepaths.save_version = 0",
            "bpy.context.preferences.filepaths.file_preview_type = 'NONE'",
            f"bpy.ops.wm.save_as_mainfile(filepath={str(target)!r}, compress=True)",
        ]
        subprocess.run([str(blender), "--background", "--factory-startup", "--disable-autoexec", str(source),
                        "--python-exit-code", "1", "--python-expr", "\n".join(expressions)],
                       cwd=work, env=env, check=True)
        return target

    def inventory():
        return {file.name: digest(file) for file in (work / "Project/Content/Regulator").iterdir() if file.is_file()}

    first = build(source)
    original_files = inventory()
    original_ids = asset_ids(first)
    original_image = capture(first)
    scene = work / "Project/Content/Scenes/Inspection.antscene"
    scene_hash = digest(scene)
    prefab = scene.with_name("PressureRegulator.antprefab")
    prefab_hash = digest(prefab)
    blue = edited_source("WheelBlue", "material.node_tree.nodes.get('Principled BSDF').inputs['Base Color']"
                         ".default_value = (.032, .18, .78, 1)\nmaterial.diffuse_color = (.032, .18, .78, 1)")
    changed = build(blue)
    changed_files = inventory()
    changed_image = capture(changed)
    assert asset_ids(changed) == original_ids and digest(scene) == scene_hash and digest(prefab) == prefab_hash
    assert set(original_files) == set(changed_files)
    payloads = [name for name in original_files if Path(name).suffix in (".antmat", ".antmesh", ".anttex")
                and original_files[name] != changed_files[name]]
    changed_pixels = sum(original_image[i:i + 3] != changed_image[i:i + 3]
                         for i in range(0, len(original_image), 3))
    assert len(payloads) == 1 and payloads[0].endswith(".antmat") and changed_pixels > 100

    invalid = edited_source("InvalidIdentity", "bpy.data.objects['Body']['antId'] = 'broken\\nid'")
    failed = build(invalid, frame=False, expect_success=False)
    rejected = imported(failed)["Import"]
    assert not rejected["Published"] and "antId" in rejected["Error"]
    assert inventory() == changed_files
    restored = build(source)
    assert asset_ids(restored) == original_ids and capture(restored) == original_image
    assert inventory() == original_files and digest(source) == source_hash and digest(scene) == scene_hash
    assert digest(prefab) == prefab_hash
    warm = build(source, frame=False)
    assert receipt(warm, "Cook")["derivedBuilds"] == 0
    native = receipt(restored, "D3D12")
    assert native["success"] and native["rhi"] == "d3d12" and native["presented"] == 6
    info = imported(restored)
    triangles, images = geometry(Path(info["GLB"]))
    geometry_report = work / "source-to-native.json"
    subprocess.run([str(blender), "--background", "--factory-startup", "--disable-autoexec", str(source),
                    "--python-exit-code", "1", "--python", str(SAMPLE / "CompareGeometry.py"), "--",
                    str(restored / "import.json"), str(geometry_report)], cwd=work, env=env, check=True)
    fidelity = json.loads(geometry_report.read_text(encoding="utf-8"))
    report = work / "verification.json"
    write_json(report, {
        "Blender": info["Blender"], "BlendSHA256": source_hash, "GLBSHA256": info["GLBSHA256"],
        "Triangles": triangles, "TotalTriangles": sum(triangles.values()), "PackedPNGDimensions": images,
        "MaximumPositionErrorMeters": max(v["MaximumPositionErrorMeters"] for v in fidelity.values()),
        "SourceToNativeGeometry": str(geometry_report),
        "AssetTypes": dict(Counter(asset["Type"] for asset in info["Import"]["Assets"])),
        "StableAssetIDs": len(original_ids), "SceneSHA256": scene_hash, "PrefabSHA256": prefab_hash,
        "ChangedPayloads": payloads,
        "ChangedPixels": changed_pixels, "FilesPreservedOnRejection": len(changed_files),
        "Rejection": rejected["Error"], "RestoredRGBIdentical": True, "RestoredGroupIdentical": True,
        "ColdDerivedBuilds": receipt(first, "Cook")["derivedBuilds"], "WarmDerivedBuilds": 0,
        "Presented": native["presented"], "Backend": native["rhi"],
        "Stage": str(restored / "Stage"), "NativeFrame": str(restored / "AntFrame.png"),
        "EditedFrame": str(changed / "AntFrame.png"), "Project": str(work / "Project/BlenderAssetLab.antproject"),
    })
    print(report)


if __name__ == "__main__":
    main()
