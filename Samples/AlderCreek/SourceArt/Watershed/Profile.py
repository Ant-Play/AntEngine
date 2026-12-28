"""Compare uncapped, hidden D3D12 renders on exactly the same camera route.

The hidden swap chain can return DXGI_STATUS_OCCLUDED. These are frame submission
intervals ending at the return of Present, never a claim about scanned-out frames.
"""
import argparse
import json
import math
from pathlib import Path
import sys

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from PrepareArt import digest, environment, run, write_json
from VerifyTown import runtime_result
from BenchmarkCadence import distribution


def submission_metrics(work, trace, frames, warmup):
    # Only short runs have a Present event for every frame. On a long run the
    # runtime still accumulates all intervals into its post-warmup histogram.
    mode = trace["mode"]
    if frames > mode["traceFrameLimit"]:
        stats = trace["overall"]["metrics"]["presentInterval"]
        if warmup != mode["warmupFrames"] or stats["samples"] != frames - warmup:
            raise ValueError("Native interval histogram has a different sampling window")
        values = {k: stats[k] for k in ("p50Ms", "p95Ms", "p99Ms", "maxMs")}
        if not all(math.isfinite(ms) and ms > 0 for ms in values.values()):
            raise ValueError("Invalid submission histogram")
        return dict(values, intervals=stats["samples"], source="runtime-histogram",
                    resolutionMs=mode["histogramResolutionMs"], quantile=mode["histogramQuantile"])
    instants = {}
    timeline = json.loads((work / "timing.json.cpu.trace.json").read_bytes())
    for e in timeline["traceEvents"]:
        if e.get("name") == "Present" and e["ph"] == "X" and e["cat"] == "cpu-steady-clock":
            frame = e["args"]["frame"]
            if frame in instants:
                raise ValueError(f"duplicate Present event at frame {frame}")
            instants[frame] = e["ts"] + e["dur"]
    if sorted(instants) != list(range(1, frames + 1)):
        raise ValueError("missing Present events")
    intervals = [instants[i] - instants[i-1] for i in range(warmup + 1, frames + 1)]
    if not all(math.isfinite(us) and us > 0 for us in intervals):
        raise ValueError("invalid submission interval")
    metrics = distribution(intervals)
    metrics["submissionsPerSecond"] = metrics.pop("meanFps")
    metrics["slowestOnePercentPerSecond"] = metrics.pop("onePercentLowFps")
    return metrics


def profile(stage, route, work, warmup=120, resolution="1920x1080", *, wait_regions=True):
    stage = stage.resolve(strict=True)
    route = route.resolve(strict=True)
    work = work.resolve()
    work.mkdir(parents=True, exist_ok=False)
    frames = json.loads(route.read_bytes())["Keys"][-1]["Frame"]
    if not 1 <= warmup < frames:
        raise ValueError("Warmup must leave a measurable interval")
    write_json(work / "settings.json", {"version": 1, "volume": 0})
    report = work / "timing.json"
    player = stage / "AntRuntime.exe"
    launch = [player, "--rhi=d3d12", "--render-hidden", "--uncapped", "--wait-regions",
              "--frames=" + str(frames), "--resolution=" + resolution, "--region-route=" + str(route),
              "--log=" + str(work / "player.log"), "--save=" + str(work / "slot.json"), "--timings=" + str(report)]
    if not wait_regions:
        launch.remove("--wait-regions")
    log = work / "run.log"
    run(launch, log, work, environment(work))
    receipt = runtime_result(log)
    trace = json.loads(report.read_bytes())
    if not (receipt["success"] and receipt["presented"] == frames and receipt["presentMode"]["uncapped"]
            and trace["success"] and trace["overall"]["submittedFrames"] == frames):
        raise RuntimeError(f"Incomplete render at {work}")
    metrics = submission_metrics(work, trace, frames, warmup)
    data = dict(resolution=resolution, adapter=trace["adapter"], manifest=digest(stage / "Manifest.json"),
                exe=digest(player), shaders=digest(stage / "Shaders/AntBuiltin.ashlib"),
                route=digest(route), frames=frames, warmup=warmup, hidden=True, waitRegions=wait_regions,
                submission=metrics, timing=trace["overall"]["metrics"], gpuPasses=trace["overall"]["gpuPasses"])
    write_json(work / "profile.json", data)
    print(work.name, metrics, flush=True)
    return data


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage", type=Path, required=True)
    p.add_argument("--work", type=Path, required=True)
    p.add_argument("--route", type=Path, default=SAMPLE / "Acceptance/TownCadenceCameras.json")
    p.add_argument("--warmup", type=int, default=120)
    p.add_argument("--resolution", default="1920x1080")
    profile(**vars(p.parse_args()))
