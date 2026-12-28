"""Identical native-resolution photos, including lighting, foliage and glass."""
import argparse
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from SourceArt.FoundryWalk.Review import Capture
from SourceArt.HighStreet.Review import CROSSINGS
from PrepareArt import digest, environment, write_json, run
from VerifyTown import path_for, ppm, save_png, runtime_result

SIZES = {1080: 1920, 1440: 2560, 2160: 3840}
VIEWS = ["arrival", "north", "market", "pot", "remedy", "aisle", "inside", "pass",
         "cinema", "foyer", "parked", "blades"]
CAMERAS = {**Capture.cameras, **CROSSINGS}


def capture(stage, work, height, preset="afternoon", views=VIEWS, hold=64):
    width = SIZES[height]
    work.mkdir(parents=True, exist_ok=False)
    keys, frames = [], {}
    for i, name in enumerate(views):
        v = CAMERAS[name]
        frames[name] = (i + 1) * hold
        for f in (1 + i * hold, frames[name]):
            keys.append(dict(Capture.route_key(f, v["eye"], v["target"]), FovY=v["fovy"]))
    total = keys[-1]["Frame"]
    route = work / "camera.json"
    write_json(route, dict(Version=1, Keys=keys))
    write_json(work / "settings.json", dict(version=1, volume=0))
    log = work / "console.log"
    timing = work / "timing.json"
    args = [stage / "AntRuntime.exe", "--rhi=d3d12", "--render-hidden", "--wait-regions",
            "--render-hz=60", "--pace-render", "--photo-mode", "--lighting-view=lit",
            "--lighting-preset=" + preset, f"--frames={total}", f"--resolution={width}x{height}",
            "--region-route=" + str(route), "--frame-capture=" + str(work / "town.ppm"),
            "--capture-frames=" + ",".join(map(str, frames.values())), "--timings=" + str(timing),
            "--log=" + str(work / "game.log"), "--save=" + str(work / "slot.json")]
    run(args, log, work, environment(work))
    receipt = runtime_result(log)
    state = json.loads(timing.read_bytes())
    if (not receipt["success"] or receipt["presented"] != total or not state["success"]
            or state["droppedAdditiveRegionChanges"] or any(row["virtualResources"]["streamFailedPages"]
                for row in state["renderFeatures"]["frames"])):
        raise ValueError(f"Incomplete camera run: {work}")
    if not all(state["renderFeatures"][k] for k in ("gi", "vg", "vt", "vsm")):
        raise ValueError("The virtual rendering and indirect lighting paths must be active")
    photos = {}
    for name, f in frames.items():
        source = path_for(work, f, total)
        w, h, pixels = ppm(source)
        if (w, h) != (width, height) or len(set(pixels[::109])) < 16:
            raise ValueError(f"Invalid native readback {name}: {w} by {h}")
        save_png(work / (name + ".png"), w, h, pixels)
        photos[name] = dict(frame=f, readback=digest(source), image=digest(work / (name + ".png")))
    write_json(work / "receipt.json", dict(manifest=digest(stage / "Manifest.json"),
               exe=digest(stage / "AntRuntime.exe"), route=digest(route), preset=preset, submitted=total,
               resolution=[width, height], shots=photos))
    print("Verified", work, width, height, preset, len(photos), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--height", type=int, choices=SIZES, required=True)
    parser.add_argument("--preset", choices=("afternoon", "blue-hour"), default="afternoon")
    parser.add_argument("--hold", type=int, choices=(64, 128), default=64)
    args = parser.parse_args()
    capture(args.stage.resolve(strict=True), args.work.resolve(), args.height, args.preset, hold=args.hold)
