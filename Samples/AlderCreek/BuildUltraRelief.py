"""Rebuild the isolated 10.62M-triangle Orpheum project through Blender and AntImport."""

import argparse
import json
import math
import os
from pathlib import Path
import uuid

from BuildTown import tools_in
from PrepareArt import BRIDGE, SAMPLE, digest, environment, run, write_json
from TownLayout import route_key


ASSET = "OrpheumReliefUltra"
SOURCE = "OrpheumRelief-Ultra"
PROJECT_NAME = "Orpheum relief – ultra"
STARTUP = "asset://Game/Scenes/Ultra.antscene"
ASSET_PREFIX = f"asset://Game/Imported/{ASSET}"
MESH_FILE = "ValleyDedication_Ultra.antmesh"
GRID = (2216, 2392)
RENDER_HZ, TOUR_FRAMES, FOV_Y = 60, 1500, 48
# Frame, eye and look-at point in Ant world coordinates, in meters.
TOUR = ((1, (-9.72, 6.40, 1.72), (-12.38, 5.26, 1.46)),
        (137, (-9.72, 6.40, 1.72), (-12.38, 5.26, 1.46)),
        (409, (-10.64, 5.52, 1.57), (-12.38, 5.26, 1.46)),
        (721, (-11.35, 5.53, 1.98), (-12.38, 5.27, 1.91)),
        (1033, (-11.58, 5.49, 1.37), (-12.38, 5.24, 1.29)),
        (1369, (-10.18, 4.14, 1.70), (-12.38, 5.26, 1.46)),
        (TOUR_FRAMES, (-10.18, 4.14, 1.70), (-12.38, 5.26, 1.46)))


def identity(role):
    return str(uuid.uuid5(uuid.NAMESPACE_URL, "urn:antengine:alder-creek:orpheum-ultra:" + role))


def property_rows(component):
    return {prop["Name"]: prop for prop in component["Properties"]}


def camera_matrix(eye, target):
    def unit(vector):
        length = math.hypot(*vector)
        return [value / length for value in vector]

    forward = unit([t - e for t, e in zip(target, eye)])
    right = unit([-forward[1], forward[0], 0])
    up = [forward[1] * right[2] - forward[2] * right[1], forward[2] * right[0] - forward[0] * right[2],
          forward[0] * right[1] - forward[1] * right[0]]
    return [*right, 0, *up, 0, *forward, 0, *eye, 1]


def showcase_route():
    def key(frame, eye, target):
        # route_key accepts the sample's Blender-axis world coordinates.
        pose = route_key(frame, (eye[1], eye[0], eye[2]), (target[1], target[0], target[2]))
        return {**pose, "FovY": FOV_Y}

    keys = []
    for (start, eye_start, look_start), (end, eye_end, look_end) in zip(TOUR, TOUR[1:]):
        for frame in range(start, end, 4):
            t = (frame - start) / (end - start)
            ease = t**3 * (10 - 15 * t + 6 * t * t)
            eye = tuple(a + (b - a) * ease for a, b in zip(eye_start, eye_end))
            target = tuple(a + (b - a) * ease for a, b in zip(look_start, look_end))
            keys.append(key(frame, eye, target))
    keys.append(key(*TOUR[-1]))
    return {"Version": 1, "Keys": keys}


def make_scene(root):
    source = json.loads((SAMPLE / "Content/Scenes/Startup.antscene").read_bytes())
    actors = {actor["Label"]: actor for actor in source["Actors"]}
    cinema = actors["Orpheum exterior"]
    [mesh] = [component for component in cinema["Components"] if any(
        prop["Name"] == "StaticMesh" and prop["Value"] == "asset://Game/Imported/OrpheumRelief/ValleyDedication.antmesh"
        for prop in component["Properties"])]
    [transform] = [component for component in cinema["Components"] if component["Id"] == cinema["RootComponent"]]
    cinema["Components"] = [transform, mesh]
    mesh["SiblingOrder"] = 0
    property_rows(mesh)["StaticMesh"]["Value"] = f"{ASSET_PREFIX}/{MESH_FILE}"
    camera = actors["Town camera"]
    _, eye, target = TOUR[0]
    property_rows(camera["Components"][0])["RelativeTransform"]["Value"]["Matrix"] = camera_matrix(eye, target)
    property_rows(camera["Components"][1])["FieldOfViewYDegrees"]["Value"] = FOV_Y
    sky = actors["Valley sky"]
    property_rows(sky["Components"][1])["Environment"]["Value"] = None
    entries = [camera, actors["Foothill sun"], sky, cinema]
    order = [component["Id"] for actor in entries for component in actor["Components"]]
    write_json(root / "Content/Scenes/Ultra.antscene", {"FileVersion": 2, "SceneId": identity("scene"),
                                                       "Actors": entries, "ComponentOrder": order})


def configure(work):
    root = work / "Project"
    project = root / "Ultra.antproject"
    if project.exists():
        descriptor = json.loads(project.read_bytes())
        if descriptor["Name"] != PROJECT_NAME or descriptor["StartupScene"] != STARTUP:
            raise ValueError(f"Unrelated project at {project}")
    else:
        if root.exists() and any(root.iterdir()):
            raise ValueError(f"Nonempty project directory without {project.name}: {root}")
        write_json(project, {"FileVersion": 1, "EngineVersion": "0.1.0", "Name": PROJECT_NAME,
                             "ContentRoots": [{"Name": "Game", "Path": "Content"}], "Modules": [], "StartupScene": STARTUP})
    if not (root / "Content/Scenes/Ultra.antscene").is_file():
        make_scene(root)

    render_path = root / "Config/Rendering.json"
    if not render_path.is_file():
        render = json.loads((SAMPLE / "Config/Rendering.json").read_bytes())
        render.update(VirtualTextures=True, VirtualGeometry=True, VirtualShadowMaps=False, DiffuseGI=False,
                      TexturePages=3072, GeometryPages=4096, DefaultPreset="afternoon")
        render["LightingPresets"]["afternoon"]["ToSun"] = [.704, -.32, .634]
        write_json(render_path, render)

    game = root / "Game"
    write_json(game / "UltraCamera.json", showcase_route())
    launcher_template = SAMPLE / "SourceArt/Ultra/Play.cmd"
    launcher = launcher_template.read_text(encoding="ascii").replace("@TOUR_FRAMES@", str(TOUR_FRAMES))
    launcher = launcher.replace("@RENDER_HZ@", str(RENDER_HZ))
    pending = game / ".Play.cmd.tmp"
    pending.write_text(launcher, encoding="ascii", newline="\r\n")
    os.replace(pending, game / "Play.cmd")

    cook_path = project.with_suffix(".antcook")
    cook = json.loads(cook_path.read_bytes()) if cook_path.is_file() else {"Version": 1}
    if cook["Version"] != 1:
        raise ValueError(f"Unsupported cook profile at {cook_path}")
    files = {entry["Path"]: entry for entry in cook.get("Files", [])}
    for source, target in (("Config/Rendering.json", "Game/rendering.json"), ("Game/UltraCamera.json", "Game/UltraCamera.json"),
                           ("Game/Play.cmd", "Game/Play.cmd")):
        files[target] = {"Source": source, "Path": target}
    cook["Files"] = list(files.values())
    write_json(cook_path, cook)
    return project


def import_ultra(work, project, blender, tools):
    env = environment(work)
    blender = [blender, "--background", "--factory-startup", "--disable-autoexec"]
    blender_script = SAMPLE / "SourceArt/BuildOrpheumRelief.py"
    blend, glb = (work / f"{SOURCE}{extension}" for extension in (".blend", ".glb"))
    pending_blend = work / f".{SOURCE}-pending.blend"
    receipt = work / f"{SOURCE}.json"
    log = work / "logs"
    run([*blender, "--threads", "8", "--python-exit-code", "13", "--python", blender_script, "--",
         "--work", work / "maps", "--output", pending_blend, "--columns", str(GRID[0]), "--rows", str(GRID[1])],
        log / f"{SOURCE}-build.log", work, env)
    os.replace(pending_blend, blend)
    run([*blender, blend, "--threads", "8", "--python-exit-code", "13", "--python", BRIDGE, "--", "--glb-only",
         "--output", glb, "--collection", "Export", "--apply-modifiers", "--expected-source-sha256", digest(blend),
         "--report", receipt], log / f"{SOURCE}-export.log", work, env)

    seed = json.loads((SAMPLE / "SourceArt/IdentitySeeds/OrpheumRelief.json").read_bytes())
    for asset in seed["Assets"]:
        asset["Id"] = identity(asset["Key"])
        if asset["Type"] == "StaticMesh":
            asset["File"] = MESH_FILE
        elif asset["Key"].endswith(".orm"):
            asset["File"] = "ValleyDedication_ORM.anttex"
    seed_path = work / f"{SOURCE}.seed.json"
    write_json(seed_path, seed)
    target = project.parent / "Content/Imported" / ASSET
    importer = tools_in(tools, "AntImport")
    run([importer, "--source", glb, "--destination", target, "--asset-prefix", ASSET_PREFIX, "--identity-seed", seed_path],
        log / f"{SOURCE}-native-import.log", work, env)
    published = json.loads((target / "import.antimport.json").read_bytes())
    exported = json.loads(receipt.read_bytes())
    if not any(dep["SHA256"] == exported["GLBSHA256"] for dep in published["InputDependencies"]):
        raise ValueError("The native import receipt does not match the exported GLB")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--blender", type=Path)
    parser.add_argument("--tools", type=Path, help="Directory containing the current AntImport build")
    parser.add_argument("--configure-only", action="store_true", help="Prepare the stage profile and tour without reimporting art")
    args = parser.parse_args()
    if not args.configure_only and (args.blender is None or args.tools is None):
        parser.error("--blender and --tools are required when rebuilding the art")
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    import msvcrt
    with (work / "ultra-build.lock").open("a+b") as lock:
        if not lock.tell():
            lock.write(b"\0")
            lock.flush()
        lock.seek(0)
        msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        project = configure(work)
        if not args.configure_only:
            import_ultra(work, project, args.blender.resolve(), args.tools.resolve())
    print(project)


if __name__ == "__main__":
    main()
