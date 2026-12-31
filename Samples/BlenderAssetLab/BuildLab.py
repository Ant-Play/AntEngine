"""Import the editable regulator, open it as an ordinary Ant project and cook a stage."""

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import uuid


SAMPLE = Path(__file__).resolve().parent
REPO = SAMPLE.parents[1]


def write_json(path, value):
    pending = path.with_name(f".{path.name}-{uuid.uuid4().hex}.tmp")
    try:
        pending.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        os.replace(pending, path)
    finally:
        pending.unlink(missing_ok=True)


def locate_tool(root, name):
    candidates = [root / (name + ".exe"), root / "RuntimeTools" / (name + ".exe"),
                  root / "programs" / name / (name + ".exe"),
                  root / "programs/AntEditor" / (name + ".exe")]
    for item in candidates:
        if item.is_file():
            return item
    # AntEditor.cmd generates a multi-configuration Visual Studio tree.
    for config in ("RelWithDebInfo", "Release", "Debug", "MinSizeRel"):
        for item in candidates:
            configured = item.parent / config / item.name
            if configured.is_file():
                return configured
    raise FileNotFoundError(f"Could not locate {name} in {root}")


def work_environment(work):
    env = os.environ.copy()
    for name, directory in {
        "TEMP": "tmp", "TMP": "tmp", "TMPDIR": "tmp",
        "LOCALAPPDATA": "local", "APPDATA": "roaming",
        "BLENDER_USER_RESOURCES": "blender", "BLENDER_USER_CONFIG": "blender/config",
        "BLENDER_USER_CACHE": "blender/cache", "XDG_CACHE_HOME": "cache",
        "CUDA_CACHE_PATH": "cache/cuda",
    }.items():
        p = work / "scratch" / directory
        p.mkdir(parents=True, exist_ok=True)
        env[name] = str(p)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    return env


def regulator_commands(meshes):
    parts = sorted(meshes, key=lambda asset: asset["Key"])
    prefab = "asset://Game/Scenes/PressureRegulator.antprefab"
    commands = [
        {"op": "create-mesh-actor", "asset": parts[0]["AssetPath"], "as": "prototype"},
        {"op": "rename-actor", "target": "$prototype", "label": "RG-04 pressure regulator"},
    ]
    for index, part in enumerate(parts[1:], start=1):
        alias = f"part{index}"
        commands.extend([
            {"op": "add-component", "target": "$prototype", "type": "StaticMeshComponent", "as": alias},
            {"op": "set-property", "target": "$" + alias, "name": "StaticMesh", "value": part["AssetPath"]},
        ])
    return commands + [
        {"op": "create-prefab", "target": "$prototype", "path": prefab},
        {"op": "delete-actor", "target": "$prototype"},
        {"op": "place-prefab", "asset": prefab, "as": "regulator"},
    ]


def scene_commands(meshes, environment):
    def unit_quaternion(*xyzw):
        magnitude = math.hypot(*xyzw)
        return [value / magnitude for value in xyzw]

    commands = [{"op": "new"}] + regulator_commands(meshes)
    commands += [
        {"op": "create-mesh-actor", "asset": "asset://Game/Studio/Crate.antmesh", "as": "floor"},
        {"op": "rename-actor", "target": "$floor", "label": "Inspection floor"},
        {"op": "set-transform", "target": "$floor", "value": {"location": [0,0,-.055], "scale": [40,40,.1]}},
        {"op": "root-component", "target": "$floor", "as": "floorMesh"},
        {"op": "set-property", "target": "$floorMesh", "name": "MaterialBaseColor", "value": [.055,.069,.076,1]},
        {"op": "create-actor", "label": "Inspection camera", "as": "camera"},
        {"op": "add-component", "target": "$camera", "type": "CameraComponent", "as": "lens"},
        {"op": "set-transform", "target": "$camera", "value": {"location": [-4.55,2.45,2.66],
         "rotation": unit_quaternion(.70321804,.42002794,.29415405,.49247777)}},
        {"op": "set-property", "target": "$lens", "name": "FieldOfViewYDegrees", "value": 24},
        {"op": "create-actor", "label": "Inspection key", "as": "key"},
        {"op": "add-component", "target": "$key", "type": "DirectionalLightComponent", "as": "sun"},
        {"op": "set-transform", "target": "$key", "value": {"rotation": unit_quaternion(0,.40,.20,.89442719)}},
        {"op": "set-property", "target": "$sun", "name": "Intensity", "value": 2.7},
        {"op": "set-property", "target": "$sun", "name": "CastShadows", "value": True},
        {"op": "set-property", "target": "$sun", "name": "ShadowResolution", "value": 1024},
        {"op": "create-actor", "label": "Studio environment", "as": "sky"},
        {"op": "add-component", "target": "$sky", "type": "SkyLightComponent", "as": "env"},
        {"op": "set-property", "target": "$env", "name": "SkyColor", "value": [.65,.73,.83,1]},
        {"op": "set-property", "target": "$env", "name": "GroundColor", "value": [.19,.20,.21,1]},
        {"op": "set-property", "target": "$env", "name": "Environment", "value": environment},
        {"op": "set-property", "target": "$env", "name": "Intensity", "value": 1.15},
    ]
    for index, (label, location, color, intensity) in enumerate([
        ("Warm inspection lamp", [-2.8,-1.8,3.6], [1,.88,.74,1], 42),
        ("Front fill", [-2,2.6,2.1], [.72,.87,1,1], 30),
        ("Edge lamp", [2.2,1.0,2.8], [1,.93,.78,1], 42),
    ]):
        actor, light = f"lamp{index}", f"point{index}"
        commands.extend([
            {"op":"create-actor", "label":label, "as":actor},
            {"op":"add-component", "type":"PointLightComponent", "target":"$" + actor, "as":light},
            {"op":"set-transform", "target":"$" + actor, "value":{"location":location}},
            {"op":"set-property", "target":"$" + light, "name":"Color", "value":color},
            {"op":"set-property", "target":"$" + light, "name":"Intensity", "value":intensity},
            {"op":"set-property", "target":"$" + light, "name":"Range", "value":7},
        ])
    commands.append({"op":"save-as", "path":"Content/Scenes/Inspection.antscene"})
    return {"version": 1, "commands": commands}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--blender", required=True, type=Path)
    parser.add_argument("--tools", required=True, type=Path, help="Ant build tree or directory containing the tools")
    parser.add_argument("--work", required=True, type=Path, help="Persistent work directory on the project drive")
    parser.add_argument("--blend", type=Path, default=SAMPLE / "SourceArt/PressureRegulator.blend")
    parser.add_argument("--capture", action="store_true", help="Run the staged D3D12 game and save its framebuffer")
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    env = work_environment(work)
    project = work / "Project/BlenderAssetLab.antproject"
    content = project.parent / "Content"
    content.mkdir(parents=True, exist_ok=True)
    initial = {"FileVersion": 1, "Name": "Blender Asset Lab", "EngineVersion": "0.1.0",
               "ContentRoots": [{"Name": "Game", "Path": "Content"}], "Modules": []}
    if not project.exists():
        write_json(project, initial)
    descriptor = json.loads(project.read_text(encoding="utf-8-sig"))
    if descriptor.get("Name") != initial["Name"]:
        raise ValueError(f"Unexpected project at {project}")
    run_dir = work / ("run-" + uuid.uuid4().hex[:12])
    run_dir.mkdir()

    def run(label, command):
        log = run_dir / (label + ".log")
        with log.open("wb") as stream:
            result = subprocess.run(list(map(str, command)), cwd=work, env=env,
                                    stdout=stream, stderr=subprocess.STDOUT)
        if result.returncode:
            detail = log.read_text(encoding="utf-8", errors="replace")[-1800:]
            raise RuntimeError(f"{label} exited {result.returncode}. See {log}\n{detail}")

    build = args.tools.resolve()
    importer = locate_tool(build, "AntImport")
    report = run_dir / "import.json"
    with args.blend.open("rb") as blend_file:
        source_hash = hashlib.file_digest(blend_file, "sha256").hexdigest()
    run("Blender", [args.blender.resolve(), "--background", "--factory-startup", "--disable-autoexec",
        args.blend.resolve(), "--python-exit-code", "1", "--python", REPO / "programs/AntImport/Blender/ExportToAnt.py",
        "--", "--output", work / "exports/PressureRegulator.glb", "--importer", importer,
        "--collection", "Export", "--destination", content / "Regulator", "--asset-prefix",
        "asset://Game/Regulator", "--report", report, "--expected-source-sha256", source_hash])
    receipt = json.loads(report.read_text(encoding="utf-8"))
    if not receipt["Import"]["Published"]:
        raise RuntimeError(receipt["Import"]["Error"])
    scene = content / "Scenes/Inspection.antscene"
    if not descriptor.get("StartupScene") and not scene.is_file():
        meshes = [asset for asset in receipt["Import"]["Assets"] if asset["Type"] == "StaticMesh"]
        if not meshes:
            raise ValueError("The Blender collection produced no Ant static meshes")
        studio = content / "Studio"
        studio.mkdir(exist_ok=True)
        gallery = REPO / "Samples/Phase2Gallery/Content/Meshes"
        for name in ["Crate.antmesh", "Crate.antmeta"]:
            shutil.copyfile(gallery / name, studio / name)
        source_env = REPO / "Samples/RepairStation/SourceArt/StationEnvironment.png"
        run("Environment", [importer, "--source", source_env, "--destination", content / "Environment",
                            "--asset-prefix", "asset://Game/Environment", "--linear"])
        env_assets = json.loads((run_dir / "Environment.log").read_text(encoding="utf-8"))["Assets"]
        environment = next(item["AssetPath"] for item in env_assets if item["Type"] == "Texture")
        scene.parent.mkdir(exist_ok=True)
        batch = run_dir / "scene-commands.json"
        write_json(batch, scene_commands(meshes, environment))
        run("Editor", [locate_tool(build, "AntEditor"), "--project", project, "--scene-commands", batch])
    if not descriptor.get("StartupScene"):
        descriptor["StartupScene"] = "asset://Game/Scenes/Inspection.antscene"
        write_json(project, descriptor)
    stage = run_dir / "Stage"
    run("Cook", [locate_tool(build, "AntCook"), "--project=" + str(project), "--stage=" + str(stage),
                 "--cache=" + str(work / "cook-cache")])
    runtime = stage / "AntRuntime.exe"
    run("Validate", [runtime, "--validate-only"])
    if args.capture:
        run("D3D12", [runtime, "--rhi=d3d12", "--rhi-validation=required", "--frames=6",
                      "--resolution=960x720", "--frame-capture=" + str(run_dir / "AntFrame.ppm"),
                      "--timings=" + str(run_dir / "timings.json")])
    print(json.dumps({"Project": str(project), "Stage": str(stage), "Run": str(run_dir),
                      "BlenderReceipt": str(report)}, ensure_ascii=False))


if __name__ == "__main__":
    main()
