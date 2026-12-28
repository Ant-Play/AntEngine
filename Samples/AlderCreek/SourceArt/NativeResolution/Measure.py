"""Profile native player renders in A/B/B/A order, with a separate streaming route.

A hidden swap chain is deliberately used throughout. Count submission intervals,
including stalls, even when DXGI reports occlusion. Do not infer scan-out rate.
"""
import argparse
from pathlib import Path
import math
import os
from statistics import mean
import sys

HERE = Path(__file__).resolve().parent
SAMPLE = HERE.parents[1]
sys.path.insert(0, str(SAMPLE))
from PrepareArt import digest, write_json
from SourceArt.NativeResolution.Capture import SIZES
from SourceArt.FoundryWalk.District import KEYS, cameras
from SourceArt.FoundryWalk.Compare import read, compare
from SourceArt.Watershed.Profile import profile, submission_metrics


def verify_run(stage, route, folder, resolution, wait):
    path = folder / "profile.json"
    p = read(path) if path.is_file() else profile(stage, route, folder, resolution=resolution, wait_regions=wait)
    t = read(folder / "timing.json")
    mode = t["mode"]
    total = read(route)["Keys"][-1]["Frame"]
    width, height = map(int, resolution.split("x"))
    if (p["route"] != digest(route) or p["frames"] != total or p["manifest"] != digest(stage/"Manifest.json")
            or p["shaders"] != digest(stage/"Shaders/AntBuiltin.ashlib") or p["exe"] != digest(stage/"AntRuntime.exe")
            or mode["warmupFrames"] != p["warmup"] or p["warmup"] != 120 or t["rhi"] != "d3d12"
            or p["resolution"] != resolution or p["waitRegions"] != wait or t["adapter"] != p["adapter"]
            or any(mode[k] for k in ("paced", "frameReadback", "vsync", "presentHz", "validation", "syntheticDeltaHz"))
            or any((mode[k+"Width"], mode[k+"Height"]) != (width, height) for k in ("requested", "lastRender"))
            or p["submission"] != submission_metrics(folder, t, total, p["warmup"])):
        raise ValueError(f"Different player, measurement or native resolution in {folder}")
    stats = t["overall"]
    budget = stats["budgetMisses"]
    data = t["renderFeatures"]["frames"]
    active = [len(r["active"]) for r in t["additiveRegionChanges"] if r["presented"]]
    if not wait and (not active or max(active) != 3 or active[-1] != 2):
        raise ValueError(f"Missing district entry/exit in {folder}")
    row = dict(p["submission"], driver=t["driver"], regions=active,
               accepted=stats.get("acceptedPresents"), trace=digest(folder/"timing.json"),
               profile=digest(path), gpuP50Ms=p["timing"]["gpuFrame"]["p50Ms"])
    if total <= mode["traceFrameLimit"]:
        events = read(folder/"timing.json.cpu.trace.json")["traceEvents"]
        instants = {e["args"]["frame"]: e["ts"] + e["dur"] for e in events
                    if e.get("name") == "Present" and e["ph"] == "X" and e["cat"] == "cpu-steady-clock"}
        row["intervalTraceMs"] = [round((instants[i] - instants[i-1]) / 1000, 4)
                                  for i in range(p["warmup"] + 1, total + 1)]
        row["over20ms"] = sum(dt > 20 for dt in row["intervalTraceMs"])
    for limit in ("33_33", "50", "100"):
        key = "over" + limit + "ms"
        value = budget["presentIntervalOver" + limit + "Ms"]
        if key in row and row[key] != value:
            raise ValueError(f"Invalid budget misses in {folder}")
        row[key] = value
    if not wait and "meanMs" in p["timing"]["presentInterval"]:
        row["submissionsPerSecond"] = 1000 / p["timing"]["presentInterval"]["meanMs"]
    if "submissionsPerSecond" in row:
        if not (0 < row["submissionsPerSecond"] < math.inf):
            raise ValueError(f"Invalid throughput in {folder}")
        native = p["timing"]["presentInterval"].get("meanMs")
        if native and abs(1000 / row["submissionsPerSecond"] - native) > .01:
            raise ValueError(f"Trace and histogram means disagree in {folder}")
    if "transientPool" in data[-1]:
        samples = [r["rasterRanges"] for r in data if r["frame"] > p["warmup"]]
        row.update(pool=data[-1]["transientPool"],
                   meanCulled={key: round(mean(v[key] for v in samples)) for key in samples[0]})
    return row


def group(pair):
    # Pool elapsed time and sample counts. Percentiles are means of the two
    # per-run percentiles, maxima and slow-frame counts cover both runs.
    n = sum(r["intervals"] for r in pair)
    per_second = None
    if all("submissionsPerSecond" in r for r in pair):
        per_second = n / sum(r["intervals"] / r["submissionsPerSecond"] for r in pair)
    all_frames = [dt for r in pair for dt in r.get("intervalTraceMs", [])]
    low = sorted(all_frames, reverse=True)[:math.ceil(n * .01)]
    return dict(intervals=n, submissionsPerSecond=per_second,
                over20ms=sum(dt > 20 for dt in all_frames) if len(all_frames) == n else None,
                slowestOnePercentPerSecond=1000 / mean(low) if len(all_frames) == n else None,
                meanAtLeast50=None if per_second is None else per_second >= 50,
                **{key: mean(r[key] for r in pair) for key in ("p50Ms", "p95Ms", "p99Ms", "gpuP50Ms")},
                bothP95Within20Ms=all(r["p95Ms"] <= 20 for r in pair),
                maxMs=max(r["maxMs"] for r in pair),
                **{key: sum(r[key] for r in pair) for key in ("over33_33ms", "over50ms", "over100ms")})


def collect(before, after, work, height, name, monitor_gpu=None, monitor_all=False):
    wait = name == "street"
    work = work / name / str(height)
    work.mkdir(parents=True, exist_ok=True)
    route = SAMPLE / "Acceptance/TownCadenceCameras.json"
    if not wait:
        route = work / "DistrictCameras.json"
        write_json(route, cameras(KEYS))
    resolution = f"{SIZES[height]}x{height}"
    inputs = (before, after, after, before)
    runs = [work / str(i) for i in range(4)]
    data = []
    for i, (stage, path) in enumerate(zip(inputs, runs)):
        print(name, resolution, i, stage, flush=True)
        if monitor_gpu is not None and (height == 2160 or monitor_all) and not (path/"profile.json").exists():
            from SourceArt.NativeResolution.AdapterMonitor import monitor
            with monitor(path, monitor_gpu):
                sample = verify_run(stage, route, path, resolution, wait)
        else:
            sample = verify_run(stage, route, path, resolution, wait)
        data.append(sample)
    if len({r["driver"] for r in data}) != 1 or any("pool" not in data[i] for i in (1, 2)):
        raise ValueError(f"Missing renderer diagnostics or changed driver in {work}")
    costs = compare(runs)
    summary = dict(before=group((data[0], data[3])), after=group((data[1], data[2])),
                   runs=data, resolution=resolution, framesPerRun=read(route)["Keys"][-1]["Frame"],
                   route=name, costs=costs)
    write_json(work/"summary.json", summary)
    print(name, height, "before", summary["before"], "after", summary["after"], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("before", "after", "work"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--monitor-gpu", type=int, help="Windows NVIDIA adapter index for all 4K runs")
    parser.add_argument("--monitor-all", action="store_true", help="Include 1080p and 1440p adapter samples")
    parser.add_argument("--heights", nargs="+", type=int, choices=SIZES, default=[2160, 1440, 1080])
    parser.add_argument("--routes", nargs="+", choices=["street", "district"], default=["street", "district"])
    args = parser.parse_args()
    a, b = args.before.resolve(strict=True), args.after.resolve(strict=True)
    if a == b or digest(a/"Game/rendering.json") != digest(b/"Game/rendering.json"):
        raise ValueError("Use different builds with identical render settings")
    if any(v for k, v in os.environ.items() if k.startswith(("ANT_RENDER_", "ANT_D3D12_"))):
        raise ValueError("Clear renderer diagnostic overrides before profiling")
    for name in args.routes:
        for height in args.heights:
            collect(a, b, args.work.resolve(), height, name, args.monitor_gpu, args.monitor_all)
