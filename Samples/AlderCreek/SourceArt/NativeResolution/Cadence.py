"""Audit frame pacing at the launcher default separately from native throughput."""
import argparse
from itertools import groupby
from math import ceil, isfinite
import os
from pathlib import Path
from statistics import mean, pstdev
import sys

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from PrepareArt import digest, environment, run, write_json
from VerifyTown import runtime_result
from SourceArt.NativeResolution.Measure import read, SIZES
from SourceArt.NativeResolution.AdapterMonitor import inspect, monitor

ROUTE = SAMPLE/"Acceptance/TownCadenceCameras.json"
HZ, START, COUNT = 60, 120, 600


def intervals(path, data, full_clock):
    # Both clocks are relative to the same player start. R31 only retained
    # individual CPU events for the first 600 frames.
    end = data["overall"]["submittedFrames"]
    events = read(path/"timing.json.cpu.trace.json")["traceEvents"]
    present = [e for e in events if e.get("ph") == "X" and e.get("name") == "Present"
               and e["cat"] == "cpu-steady-clock"]
    if ([e["args"]["frame"] for e in present] != list(range(1, min(end, data["mode"]["traceFrameLimit"])+1))
            or data["mode"]["warmupFrames"] != START):
        raise ValueError(f"Missing or reordered timestamps at {path}")
    times = [(e["ts"]+e["dur"])/1000 for e in present]
    if full_clock:
        clock = data["submissionClock"]
        if (clock["omitted"] or clock["frames"] != list(range(1, end+1))
                or len(clock["returnWallMs"]) != end
                or any(abs(t-u) > .001 for t, u in zip(clock["returnWallMs"], times))):
            raise ValueError(f"Submission clock disagrees with CPU trace at {path}")
        times = clock["returnWallMs"]
    result = [round(times[i]-times[i-1], 4) for i in range(START, end)]
    stats = data["overall"]["metrics"]["presentInterval"]
    if (not all(isfinite(x) and x > 0 for x in result) or len(result) != stats["samples"]
            or abs(mean(result)-stats["meanMs"]) > .001 or abs(max(result)-stats["maxMs"]) > .001):
        raise ValueError(f"Interval histogram does not match the frame log at {path}")
    return result


def summary(series, paced=False):
    # Never compare adjacent frames across two runs, or splice slow streaks.
    values = sorted(v for row in series for v in row)
    change = sorted(round(abs(a-b), 4) for row in series for a,b in zip(row, row[1:]))
    def percentile(seq, p):
        return round(seq[ceil(len(seq)*p/100)-1], 4)
    streaks = [len(list(items)) for row in series for late, items in groupby(row, key=lambda x: x > 20) if late]
    result = dict(intervals=len(values), submissionsPerSecond=1000/mean(values), stddevMs=pstdev(values),
                  minMs=values[0], p50Ms=percentile(values, 50), p95Ms=percentile(values, 95),
                  p99Ms=percentile(values, 99), maxMs=values[-1], adjacentPairs=len(change),
                  adjacentP95Ms=percentile(change, 95), adjacentOver4Ms=sum(v > 4 for v in change),
                  over20ms=sum(x > 20 for x in values), over25ms=sum(x > 25 for x in values),
                  over33_33ms=sum(x > 1000/30 for x in values), over50ms=sum(x > 50 for x in values),
                  burstsOver20ms=len(streaks), longestOver20ms=max(streaks, default=0))
    # Count complete 60-frame windows only. The slowest sustained view can
    # be quite different from one unusually late return.
    windows = [sum(row[i:i+60]) for row in series for i in range(len(row)-59)]
    result.update(slowest60PerSecond=60000/max(windows) if windows else None,
                  slowestOnePercentPerSecond=1000/mean(values[-ceil(len(values)*.01):]))
    if paced:
        result.update(short=sum(x < 1000/HZ-1 for x in values), late=sum(x > 1000/HZ+1 for x in values))
    return result


def identity(stage, folder, size):
    return dict(resolution=size, hz=HZ, route=digest(ROUTE), manifest=digest(stage/"Manifest.json"),
                exe=digest(stage/"AntRuntime.exe"), shaders=digest(stage/"Shaders/AntBuiltin.ashlib"),
                timing=digest(folder/"timing.json"), cpu=digest(folder/"timing.json.cpu.trace.json"),
                log=digest(folder/"run.log"))


def collect(stage, folder, size, gpu):
    if (folder/"profile.json").is_file():
        return
    folder.mkdir(exist_ok=True, parents=True)
    write_json(folder/"settings.json", dict(version=1, volume=0))
    with monitor(folder, gpu):
        run([stage/"AntRuntime.exe", "--rhi=d3d12", "--render-hidden", f"--present-hz={HZ}", "--wait-regions",
             f"--frames={COUNT}", "--resolution="+size, "--region-route="+str(ROUTE),
             "--log="+str(folder/"player.log"), "--save="+str(folder/"slot.json"),
             "--timings="+str(folder/"timing.json")], folder/"run.log", folder, environment(folder))
        write_json(folder/"profile.json", identity(stage, folder, size))


def paced(before, after, work, gpu=None):
    if (read(ROUTE)["Keys"][-1]["Frame"] != COUNT or before == after or
            digest(before/"Game/rendering.json") != digest(after/"Game/rendering.json")):
        raise ValueError("Use the unchanged cadence route and rendering configuration")
    all_runs = {}
    quality, device = None, None
    for height in sorted(SIZES, reverse=True):
        size = f"{SIZES[height]}x{height}"
        records, timings = [], []
        for i, stage in enumerate((before, after, after, before)):
            path = work/str(height)/str(i)
            if gpu is not None:
                print(size, i, stage, flush=True)
                collect(stage, path, size, gpu)
            data = read(path/"timing.json")
            mode, features = data["mode"], data["renderFeatures"]
            settings = {k:v for k,v in features.items() if k != "frames"}
            hw = (data["adapter"], data["driver"])
            receipt = runtime_result(path/"run.log")
            if (read(path/"profile.json") != identity(stage, path, size)
                    or not receipt["success"] or receipt["presented"] != COUNT or receipt["presentMode"]["uncapped"]
                    or not data["success"] or data["rhi"] != "d3d12" or data["overall"]["submittedFrames"] != COUNT
                    or not mode["paced"] or mode["presentHz"] != HZ or data["droppedAdditiveRegionChanges"]
                    or any(mode[k] for k in ("validation", "syntheticDeltaHz", "vsync", "frameReadback"))
                    or any((mode[k+"Width"], mode[k+"Height"]) != (SIZES[height], height)
                           for k in ("requested", "lastRender"))
                    or not all(features[k] for k in ("vg", "vt", "vsm", "gi"))
                    or (device is not None and hw != device) or (quality is not None and settings != quality)):
                raise ValueError(f"Player, device, settings or trace changed at {path}")
            quality, device = settings, hw
            row = intervals(path, data, i in (1, 2))
            records.append(dict(profile=digest(path/"profile.json"), manifest=digest(stage/"Manifest.json"),
                                accepted=data["overall"]["acceptedPresents"], monitor=inspect(path),
                                intervalsMs=row, stats=summary([row], True)))
            timings.append(row)
        result = dict(before=summary([timings[0], timings[3]], True), after=summary(timings[1:3], True))
        if gpu is not None:
            print(size, result, flush=True)
        all_runs[str(height)] = dict(**result, runs=records)
    return dict(presentHz=HZ, warmup=START, route=digest(ROUTE), sizes=all_runs,
                adapter=device[0], driver=device[1], settings=quality)


def route_summary(root, route, height):
    rows = {}
    for version, order in (("before", (0, 3)), ("after", (1, 2))):
        fresh = version == "after"
        runs, samples, costs = [], [], []
        for group in ("matrix", "recheck"):
            for index in order:
                path = root/group/route/height/str(index)
                data = read(path/"timing.json")
                frames = data["overall"]["submittedFrames"]
                if fresh or route == "street":
                    runs.append(intervals(path, data, fresh))
                passes = data["overall"]["gpuPasses"]
                costs.append(sum(value["meanMs"]*value["samples"] for name,value in passes.items()
                                 if name.startswith("LocalShadow."))/(frames-START))
                # Detailed feature counters are sparse after frame 600, unlike the submission clock.
                samples.extend(f for f in data["renderFeatures"]["frames"] if f["frame"] > START)
        shadow = [f["localShadows"] for f in samples]
        entry = dict(localGpuMs=mean(costs), featureSamples=len(samples),
                     peakAtlasBytes=max(f["bytes"] for f in shadow))
        if runs:
            entry["timing"] = summary(runs)
        if fresh:
            resources = [f["virtualResources"] for f in samples]
            entry.update(feedbackBlocks=mean(f["feedbackBlocks"] for f in resources),
                         feedbackTextures=mean(f["feedbackTextures"] for f in resources),
                         stationaryFills=sum(f["stationaryFills"] for f in shadow),
                         stationaryRestores=sum(f["stationaryRestores"] for f in shadow))
        rows[version] = entry
    return rows


def review(root, before, after, report, log):
    import json
    from SourceArt.NativeResolution.StageRenderer import GENERATED, VARIANTS
    proofs = [json.loads(line.split("LocalShadowRestoreProof ")[1]) for line in log.splitlines()
              if "LocalShadowRestoreProof {" in line]
    if proofs != [dict(fills=2, restores=2, matched=True)]:
        raise ValueError("Missing stationary depth and moving occluder GPU comparison")
    refreshed = {}
    for name in VARIANTS:
        src = before.parent/(name+".cook.json")
        dst = read(after.parent/src.name)
        expected = read(src)["StageFiles"]
        changed = {k for k,v in dst["StageFiles"].items() if expected.get(k) != v}
        record = dst["RuntimeRefresh"]
        if (expected.keys() != dst["StageFiles"].keys() or changed != GENERATED
                or record["sourceCook"] != digest(src) or record["replacedFiles"] != sorted(GENERATED)
                or record["sourceManifest"] != digest(before.parent/name/"Manifest.json")
                or record["sharedAssetFiles"] != sum(k.startswith("Assets/") for k in expected)):
            raise ValueError(f"Staged runtime did not retain the verified assets for {name}")
        refreshed[name] = record
    cap = paced(before, after, root/"paced")
    if (cap["adapter"] != report["adapter"] or cap["driver"] != report["driver"]
            or any(cap["settings"][k] != v for k,v in report["quality"].items())
            or any(f["monitor"]["adapter"] != report["telemetry"]["samples"][0]["adapter"]
                   for size in cap["sizes"].values() for f in size["runs"])):
        raise ValueError("Different hardware or quality in cadence comparison")
    native = {name: {str(h): route_summary(root, name, str(h)) for h in SIZES} for name in ("street", "district")}
    for height, pair in native["street"].items():
        entry = pair["after"]
        if not (entry["stationaryRestores"] and 0 < entry["feedbackBlocks"] < entry["feedbackTextures"]):
            raise ValueError(f"Missing cached shadow or packed feedback in {height}p")
    return dict(paced=cap, uncapped=native, refresh=refreshed, shadowProof=proofs[0],
                quantiles="nearest rank pooled intervals, no change or streak crosses runs",
                counters="feature frames after warmup, sparse after 600. District R31 lacks full return clock")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("before", "after", "work"):
        parser.add_argument("--"+key, type=Path, required=True)
    parser.add_argument("--monitor-gpu", type=int, required=True)
    options = parser.parse_args()
    if any(v for k,v in os.environ.items() if k.startswith(("ANT_RENDER_", "ANT_D3D12_"))):
        raise ValueError("Clear renderer overrides before profiling")
    paced(options.before.resolve(strict=True), options.after.resolve(strict=True), options.work.resolve(),
          options.monitor_gpu)
