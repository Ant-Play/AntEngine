"""Compare full precision surface lighting to the same player's forward path."""
import argparse
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, write_json
from SourceArt.NativeResolution.Capture import capture, VIEWS
from SourceArt.NativeResolution.Measure import read

FLAG = "ANT_RENDER_FORWARD_ONLY"
RESOLVE = "SwapChainSceneBasePass.SurfaceLighting"


def verify_capture(stage, folder, expect_resolve):
    receipt = read(folder/"receipt.json")
    t = read(folder/"timing.json")
    if (receipt["manifest"] != digest(stage/"Manifest.json") or receipt["exe"] != digest(stage/"AntRuntime.exe")
            or digest(folder/"camera.json") != receipt["route"] or receipt["resolution"] != [3840, 2160]
            or receipt["submitted"] != 128 * len(VIEWS) or list(receipt["shots"]) != VIEWS
            or receipt["preset"] != "afternoon" or not t["success"] or t["droppedAdditiveRegionChanges"]
            or t["mode"]["lastRenderWidth"] != 3840 or t["mode"]["lastRenderHeight"] != 2160):
        raise ValueError(f"Different build or camera capture in {folder}")
    features = t["renderFeatures"]
    if not all(features[key] for key in ("gi", "vg", "vt", "vsm")) or any(
            r["virtualResources"]["streamFailedPages"] for r in features["frames"]):
        raise ValueError(f"Missing features or stream failure in {folder}")
    stats = t["overall"]["gpuPasses"]
    samples = stats.get(RESOLVE, {}).get("samples", 0)
    if samples != (stats["SwapChainSceneBasePass"]["samples"] if expect_resolve else 0):
        raise ValueError(f"Unexpected surface resolve count {samples} in {folder}")
    return dict(route=receipt["route"], trace=digest(folder/"timing.json"), resolveSamples=samples,
                peakLocalBytes=max(r["dxgiLocalBytes"] for r in features["frames"]))


def run(stage, root):
    from SourceArt.NativeResolution.Compare import compare

    if FLAG in os.environ:
        raise ValueError("Start without renderer overrides")
    current = root/"settled/new/2160/day"
    fallback = root/"forward-only"
    a = verify_capture(stage, current, True)
    if not (fallback/"receipt.json").exists():
        os.environ[FLAG] = "1"
        try:
            capture(stage, fallback, 2160, hold=128)
        finally:
            os.environ.pop(FLAG, None)
    b = verify_capture(stage, fallback, False)
    if a["route"] != b["route"]:
        raise ValueError("Reference path differs")
    result = compare(fallback, current)
    result.update(exe=digest(stage/"AntRuntime.exe"), shaders=digest(stage/"Shaders/AntBuiltin.ashlib"),
                  forward=b, deferred=a, override=FLAG)
    write_json(root/"checked/forward.json", result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    run(args.stage.resolve(strict=True), args.work.resolve())
