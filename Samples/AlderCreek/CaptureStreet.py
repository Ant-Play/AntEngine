"""Capture the player at the exact camera transforms used by the Blender reference."""

import argparse
import json
from pathlib import Path

from PrepareArt import digest, run, environment, write_json
from TownLayout import route_key
from VerifyTown import path_for, runtime_result, ppm

CAMERAS = Path(__file__).parent / "SourceArt/StreetStudy/Cameras.json"
HOLDS = {"day": 138, "tour": 126, "dusk": 148}


def capture(stage, folder, task):
    views = json.loads(CAMERAS.read_bytes())
    hold = HOLDS[task]
    preset = "blue-hour" if task == "dusk" else "afternoon"
    keys = []
    shots = {}
    for i, name in enumerate(views[task]):
        view = views["views"][name]
        for frame in (1 + i * hold, (i + 1) * hold):
            keys.append(dict(route_key(frame, view["eye"], view["target"]), FovY=view["fovy"]))
        shots[name] = keys[-1]["Frame"]
    folder.mkdir(parents=True, exist_ok=True)
    if (folder / "shots.json").exists():
        raise ValueError(f"Already recorded {folder}. Select a new work folder.")
    route = folder / "cameras.json"
    write_json(route, {"Version": 1, "Keys": keys})
    last = max(shots.values())
    runtime = stage / "AntRuntime.exe"
    cmd = [
        runtime,
        "--rhi=d3d12",
        "--render-hidden",
        "--wait-regions",
        "--photo-mode",
        "--render-hz=60",
        "--pace-render",
        f"--frames={last}",
        "--resolution=1920x1080",
        "--region-route=" + str(route),
        "--lighting-view=lit",
        "--lighting-preset=" + preset,
        "--frame-capture=" + str(folder / "town.ppm"),
        "--capture-frames=" + ",".join(map(str, shots.values())),
        "--timings=" + str(folder / "timing.json"),
        "--log=" + str(folder / "engine.log"),
        "--save=" + str(folder / "slot.json"),
    ]
    log = folder / "console.log"
    run(cmd, log, folder, environment(folder))
    result = runtime_result(log)
    if not result["success"] or result["presented"] != last:
        raise ValueError(f"Failed to complete {task}")
    images = {}
    for key, frame in shots.items():
        path = path_for(folder, frame, last)
        width, height, _ = ppm(path)
        if (width, height) != (1920, 1080):
            raise ValueError(path)
        images[key] = path.name
    write_json(
        folder / "shots.json",
        dict(
            manifest=digest(stage / "Manifest.json"),
            exe=digest(runtime),
            route=digest(route),
            preset=preset,
            size="1920x1080",
            images=images,
        ),
    )
    print(task, len(images), "native captures", flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage", type=Path, required=True)
    p.add_argument("--work", type=Path, required=True)
    p.add_argument("--groups", choices=HOLDS, nargs="+", default=list(HOLDS))
    args = p.parse_args()
    for task in args.groups:
        capture(args.stage.resolve(strict=True), args.work.resolve() / task, task)
