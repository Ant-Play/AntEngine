"""Check a normal new game in an invisible swap chain, using a private save directory."""
import argparse
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from PrepareArt import digest, environment, run, write_json
from VerifyTown import ppm, runtime_result, save_png


def inspect(stage, work):
    work.mkdir(exist_ok=False, parents=True)
    player = stage / "AntRuntime.exe"
    launcher = stage / "Game/Play.cmd"
    text = launcher.read_text(encoding="utf-8")
    if 'set "TOWN_RESOLUTION=1920x1080"' not in text or 'set "TOWN_CLOCK=--present-hz=60"' not in text:
        raise ValueError("The launcher defaults have changed")
    write_json(work / "settings.json", {"version": 1, "volume": 0})
    log = work / "console.log"
    trace = work / "timing.json"
    image = work / "start.ppm"
    frames = 480
    args = [player, "--rhi=d3d12", "--render-hidden", "--resolution=1920x1080", "--present-hz=60",
            "--frames=" + str(frames), "--save=" + str(work / "save.json"), "--log=" + str(work / "game.log"),
            "--timings=" + str(trace), "--frame-capture=" + str(image)]
    run(args, log, work, environment(work))
    status = runtime_result(log)
    report = json.loads(trace.read_bytes())
    if (not status["success"] or status["presented"] != frames or not report["success"]
            or report["mode"]["presentHz"] != 60 or report["droppedAdditiveRegionChanges"]):
        raise ValueError(f"Incomplete session at {work}")
    samples = report["renderFeatures"]["frames"]
    if (len(samples) != frames or samples[-1]["activeRegions"] < 2
            or any(row["virtualResources"]["streamFailedPages"] for row in samples)):
        raise ValueError("Missing startup neighborhood or resident pages")
    width, height, data = ppm(image)
    if (width, height) != (1920, 1080) or len(set(data[::83])) < 32:
        raise ValueError("Invalid initial view")
    save_png(work / "start.png", width, height, data)
    proof = dict(launcher=digest(launcher), player=digest(player), manifest=digest(stage / "Manifest.json"),
                 submitted=frames, hidden=True, resolution=[width, height], presentHz=60, waitRegions=False,
                 lastRegions=samples[-1]["activeRegions"], readback=digest(image), png=digest(work / "start.png"))
    write_json(work / "launch.json", proof)
    print("Hidden startup, default pacing, no camera route", frames, proof["manifest"])


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage", type=Path, required=True)
    p.add_argument("--work", type=Path, required=True)
    args = p.parse_args()
    inspect(args.stage.resolve(strict=True), args.work.resolve())
