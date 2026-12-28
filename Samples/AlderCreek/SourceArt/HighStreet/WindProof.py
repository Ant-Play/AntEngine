"""Compare the range culler against whole-caster depth at the same animated poses."""
import argparse
import json
import os
from pathlib import Path
import sys
import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from VerifyFoliage import VIEWS
from VerifyTown import path_for, ppm
from SourceArt.FoundryWalk.Review import shots
from SourceArt.Promenade.Capture import cameras
from PrepareArt import digest, write_json


def read(path):
    return json.loads(path.read_bytes())


def audit(stage, work):
    for name in ("sidewalk", "alley", "entry", "oak"):
        eye, target = VIEWS[name]
        cameras["wind-" + name] = dict(eye=eye, target=target, fovy=56)
    views = ["arrival", "wind-sidewalk", "market", "pot", "wind-alley", "wind-entry", "wind-oak", "cross"]
    hold = 72
    option = "ANT_RENDER_WHOLE_WIND_SHADOWS"
    previous = os.environ.get(option)
    manifest = digest(stage / "Manifest.json")
    totals = {}
    before = None
    try:
        for mode in ("whole", "ranges"):
            target = work / mode
            os.environ[option] = "1" if mode == "whole" else "0"
            shots(stage, target, views, "blue-hour", hold)
            capture = read(target / "receipt.json")
            if capture["manifest"] != manifest or capture["route"] != digest(target / "route.json"):
                raise ValueError("Unverified capture")
            state = read(target / "timing.json")
            frames = state["renderFeatures"]["frames"]
            if (len(frames) != hold * len(views) or state["droppedAdditiveRegionChanges"]
                    or any(r["virtualResources"]["streamFailedPages"] for r in frames)):
                raise ValueError(f"Incomplete run at {target}")
            # Shadow updates depend on fixed world time. A different count
            # of wind faces or disabled animation would invalidate this control.
            counts = [(r["frame"], r["localShadows"]["windFaces"],
                       r["temporal"]["foliageWindMeters"]) for r in frames]
            if not any(v[1] > 0 and v[2] > 0 for v in counts):
                raise ValueError("No animated shadow receivers")
            schedule = (capture["route"], counts)
            if before is not None and before != schedule:
                raise ValueError("The optimizer changed the animated face schedule")
            before = schedule
            totals[mode] = {k: sum(r["localShadows"][k] for r in frames) for k in (
                "windInputTriangles", "windRejectedTriangles", "windFaces", "renderedFaces")}
            work_per_frame = [r["localShadows"]["windRangeBuildTriangles"] for r in frames]
            totals[mode]["maxBuildTriangles"] = max(work_per_frame)
            totals[mode]["buildFrames"] = sum(x > 0 for x in work_per_frame)
            if mode == "whole" and any(work_per_frame):
                raise ValueError("The disabled path still scheduled range preparation")
            if mode == "ranges" and (not 0 < max(work_per_frame) <= 8192 or totals[mode]["buildFrames"] < 2):
                raise ValueError("Expected bounded preparation over multiple frames")
    finally:
        if previous is None:
            os.environ.pop(option, None)
        else:
            os.environ[option] = previous
    counts = totals["ranges"]
    if totals["whole"]["windRejectedTriangles"] or not (0 < counts["windRejectedTriangles"] < counts["windInputTriangles"]):
        raise ValueError("Wind shadow optimization was not exercised")
    if totals["whole"]["windInputTriangles"] != counts["windInputTriangles"]:
        raise ValueError("The two passes did not start with the same candidate geometry")
    deltas = {}
    for i, key in enumerate(views, start=1):
        pair = []
        for mode in ("whole", "ranges"):
            w, h, data = ppm(path_for(work / mode, i * hold, hold * len(views)))
            if (w, h) != (1920, 1080):
                raise ValueError("Unexpected shadow test dimensions")
            pair.append(np.frombuffer(data, np.uint8).reshape(h, w, 3).astype(np.int16))
        delta = np.abs(pair[0] - pair[1])
        deltas[key] = dict(meanAbs8bit=float(delta.mean()), peak=int(delta.max()),
                           fractionOver8=float(np.mean(delta.max(axis=2) > 8)))
    result = dict(manifest=manifest, route=before[0], framesPerRun=len(before[1]),
                  totals=totals, images=deltas)
    write_json(work / "proof.json", result)
    print("Plant shadow check", totals, "worst mean", max(v["meanAbs8bit"] for v in deltas.values()))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage", type=Path, required=True)
    p.add_argument("--work", type=Path, required=True)
    args = p.parse_args()
    audit(args.stage.resolve(strict=True), args.work.resolve())
