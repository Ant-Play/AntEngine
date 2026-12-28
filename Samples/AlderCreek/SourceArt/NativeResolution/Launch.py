"""Render the three default gameplay sizes in an isolated, hidden Win32 session."""
from pathlib import Path
import argparse
import sys
import re
import json

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from SourceArt.NativeResolution.Capture import SIZES
from PrepareArt import digest, environment, write_json, run
from VerifyTown import ppm, runtime_result, save_png


def inspect(stage, output):
    folder = stage / "Game"
    launcher = (folder / "Play.cmd").read_text(encoding="utf-8")
    if 'set "TOWN_RESOLUTION=1920x1080"' not in launcher or 'set "TOWN_CLOCK=--present-hz=60"' not in launcher:
        raise ValueError("Unexpected default launch mode")
    options = dict(re.findall(r'if /i "%~1"=="([^"]+)" \(\s*set "TOWN_RESOLUTION=(\d+x\d+)"', launcher))
    for option, size in (("2k", "2560x1440"), ("4k", "3840x2160")):
        if options.get(option) != size:
            raise ValueError(f"Missing launcher alias {option}")
    invocations = [line for line in launcher.splitlines() if line.startswith('"%~dp0..\\AntRuntime.exe"')]
    if len(invocations) != 2 or any('"--resolution=%TOWN_RESOLUTION%" %TOWN_CLOCK%' not in line
                                    for line in invocations):
        raise ValueError("Both the normal and log-free paths must use the chosen resolution and pace")
    proof = {}
    for h, w in SIZES.items():
        name = f"{h}p"
        size = options[name]
        entry = folder / ("Play.cmd" if h == 1080 else f"Play-{h}p.cmd")
        if size != f"{w}x{h}" or (h != 1080 and entry.read_text(encoding="utf-8").strip() != f'@"%~dp0Play.cmd" {h}p'):
            raise ValueError(f"Unexpected game launcher {entry}")
        work = output / name
        work.mkdir(exist_ok=False, parents=True)
        write_json(work/"settings.json", {"version": 1, "volume": 0})
        frames = 360
        trace = work / "timing.json"
        image = work / "view.ppm"
        commands = [stage/"AntRuntime.exe", "--render-hidden", "--rhi=d3d12", "--resolution="+size,
                    "--present-hz=60", "--frames="+str(frames), "--frame-capture="+str(image),
                    "--save="+str(work/"save.json"), "--log="+str(work/"game.log"), "--timings="+str(trace)]
        run(commands, work/"run.log", work, environment(work))
        state = runtime_result(work/"run.log")
        timing = json.loads(trace.read_bytes())
        features = timing["renderFeatures"]
        if (not state["success"] or state["presented"] != frames or not timing["success"]
                or not timing["mode"]["paced"] or timing["mode"]["presentHz"] != 60
                or timing["droppedAdditiveRegionChanges"] or timing["overall"]["submittedFrames"] != frames
                or not all(features[k] for k in ("gi", "vt", "vg", "vsm"))
                or (timing["mode"]["lastRenderWidth"], timing["mode"]["lastRenderHeight"]) != (w, h)
                or features["frames"][-1]["activeRegions"] < 2
                or any(x["virtualResources"]["streamFailedPages"] for x in features["frames"])):
            raise ValueError(f"Startup failed at {size}")
        x, y, pixels = ppm(image)
        if (x, y) != (w, h) or len(set(pixels[::137])) < 32:
            raise ValueError(f"Incomplete native image {name}")
        save_png(work/"view.png", w, h, pixels)
        proof[name] = dict(submitted=frames, resolution=[w, h], entry=entry.name,
                           cmd=digest(entry), view=digest(image), png=digest(work/"view.png"),
                           finalRegions=features["frames"][-1]["activeRegions"], trace=digest(trace))
        print("Startup", size, frames, "frames", flush=True)
    write_json(output/"launch.json", dict(manifest=digest(stage/"Manifest.json"),
               player=digest(stage/"AntRuntime.exe"), hidden=True, samples=proof))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage", type=Path, required=True)
    p.add_argument("--work", type=Path, required=True)
    args = p.parse_args()
    inspect(args.stage.resolve(strict=True), args.work.resolve())
