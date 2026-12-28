"""Capture a vehicle-free street from the game and two interiors into six faces per position and lighting preset."""

import argparse
import json
import shutil
import sys
from pathlib import Path

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from BuildTown import TownBuild
from PrepareArt import digest, environment, run, write_json
from TownLayout import route_key
from VerifyTown import runtime_result, path_for

EYE = (-6.32, 0.44, 1.41)
# Engine-space XYZ. The final panel packs two presets per row.
INTERIORS = {"redbird": (4.04, 14.0, 1.64), "orpheum": (-15.47, 0.0, 1.66)}
FACES = ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1))


def prepare(tools, work):
    # Render with a plain sky, without the parked vehicles that will receive the probe.
    project = TownBuild(tools, work, work / "art")
    if project.root.exists():
        raise ValueError("Use a fresh directory for a new bake, or --only-capture on a cooked project")
    project.open_project()
    imported = project.root / "Content/Imported"
    skip = set()
    for source in (SAMPLE / "Content/Imported").iterdir():
        if not source.is_dir():
            continue
        target = imported / source.name
        if not target.exists():
            shutil.copytree(source, target)
        for a in json.loads((target / "import.antimport.json").read_bytes())["Assets"]:
            if a["Key"].startswith(("mesh:street.auto.", "mesh:silver.motors.", "mesh:foundry.motors.")):
                skip.add(a["AssetPath"])
    strip_receivers(project.root, skip)
    project.stage(False)


def strip_receivers(folder, skip):
    """Never bake a second image of a moving vehicle or a person into the fixed reflection probes."""
    path = folder / "Content/Scenes/Startup.antscene"
    scene = json.loads(path.read_bytes())
    for actor in scene["Actors"][:]:
        if any(p["Name"] == "TypeId" and p["Value"] in ("alder.streetcar","alder.stroll")
               for c in actor["Components"] for p in c["Properties"]):
            for c in actor["Components"]:
                scene["ComponentOrder"].remove(c["Id"])
            scene["Actors"].remove(actor)
            continue
        for c in actor["Components"][:]:
            fields = {p["Name"]: p for p in c["Properties"]}
            if fields.get("StaticMesh", {}).get("Value") in skip:
                actor["Components"].remove(c)
                scene["ComponentOrder"].remove(c["Id"])
                for other in actor["Components"]:
                    if c["Parent"] == other["Parent"] and other["SiblingOrder"] > c["SiblingOrder"]:
                        other["SiblingOrder"] -= 1
    write_json(path, scene)
    for interior in (folder / "Content/Scenes").glob("*.antscene"):
        if interior == path:
            continue
        room = json.loads(interior.read_bytes())
        people = [a for a in room["Actors"] if any(
            p["Name"] == "TypeId" and p["Value"] == "alder.resident"
            for c in a["Components"] for p in c["Properties"])]
        if people:
            for actor in people:
                for component in actor["Components"]:
                    room["ComponentOrder"].remove(component["Id"])
                room["Actors"].remove(actor)
            write_json(interior, room)
    conf = folder / "Config/Rendering.json"
    settings = json.loads(conf.read_bytes())
    settings.pop("ReflectionBox", None)
    settings.pop("ReflectionGrid", None)
    settings.pop("InteriorReflectionBoxes", None)
    settings["TemporalAA"] = True
    settings["ScreenReflections"] = False
    settings["FilmicToneCurve"] = False
    settings["PhotographicCamera"] = False
    settings["FoliageWind"] = 0.0
    settings["ScreenDiffuseStrength"] = 0.0
    for preset in settings["LightingPresets"].values():
        preset.pop("ReflectionLayer", None)
        preset["ExposureEV"] = -2
    write_json(conf, settings)
    plain = Path(__file__).with_name("Dome.anttex")
    shutil.copyfile(plain, folder / "Content/Environment/ValleySky.anttex")


def shoot(work, preset, name="", eye=EYE):
    folder = work / (f"{name}-{preset}" if name else preset)
    folder.mkdir(exist_ok=True)
    stage = work / "Stage"
    route = folder / "capture.json"
    keys = []
    x, y, z = eye
    for i, (a, b, c) in enumerate(FACES):
        for frame in (1 + i * 144, (i + 1) * 144):
            keys.append(dict(route_key(frame, (y, x, z), (y + b, x + a, z + c)), FovY=90))
    write_json(route, {"Version": 1, "Keys": keys})
    times = list(range(144, 865, 144))
    cmd = [
        stage / "AntRuntime.exe",
        "--rhi=d3d12",
        "--photo-mode",
        "--render-hidden",
        "--render-hz=60",
        "--pace-render",
        "--wait-regions",
        "--resolution=1024x1024",
        "--frames=864",
        "--region-route=" + str(route),
        "--capture-frames=" + ",".join(map(str, times)),
        "--lighting-preset=" + preset,
        "--frame-capture=" + str(folder / "town.ppm"),
        "--save=" + str(folder / "slot.json"),
        "--log=" + str(folder / "engine.log"),
    ]
    run(cmd, folder / "console.log", folder, environment(folder))
    if runtime_result(folder / "console.log")["presented"] != 864:
        raise ValueError("Incomplete reflection capture")
    write_json(
        folder / "faces.json",
        {
            "manifest": digest(stage / "Manifest.json"),
            "position": eye,
            "frames": [digest(path_for(folder, t, 864)) for t in times],
        },
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--tools", type=Path, required=True)
    parser.add_argument("--only-capture", action="store_true")
    args = parser.parse_args()
    root = args.work.resolve()
    root.mkdir(parents=True, exist_ok=True)
    if not args.only_capture:
        prepare(args.tools.resolve(), root)
    for name in ("afternoon", "blue-hour"):
        shoot(root, name)
        for room, eye in INTERIORS.items():
            shoot(root, name, room, eye)
