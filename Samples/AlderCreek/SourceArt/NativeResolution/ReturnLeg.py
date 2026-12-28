"""Replay the slowest sustained return view with per-pass CPU and GPU traces."""
import argparse
from collections import defaultdict
import os
from pathlib import Path
from statistics import mean
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, write_json
from SourceArt.FoundryWalk.District import KEYS, cameras
from SourceArt.NativeResolution.Measure import read, verify_run
from SourceArt.NativeResolution.RoundTrip import slowest_views
from SourceArt.NativeResolution.AdapterMonitor import monitor, inspect

GPU = ("Frame", "SwapChainSceneBasePass", "SwapChainSceneBasePass.SurfaceLighting",
       "SwapChainSceneBasePass.ThinGlass", "ScreenOcclusion.CameraDepth",
       "DirectionalShadowDepth", "VirtualShadow.RenderPages", "DiffuseGI.TraceProbes",
       "LocalShadow.RenderFaces", "LocalShadow.CacheStationary")
CPU = ("RuntimeFrame", "AcquireCommands", "BuildRenderGraph", "ExecuteRenderGraph")


def route_and_window(trips):
    # The full CPU/GPU event stream covers at most 600 frames. Keep the
    # approach to the diner and the exit with their original camera spacing.
    legs = read(trips/"summary.json")["trips"]
    windows = slowest_views(trips, legs)
    slow = windows[min(range(len(legs)), key=lambda i: legs[i]["slowest60PerSecond"])]
    source = [k for k in reversed(KEYS) if 258 <= k[0] <= 818]
    top = 600 + source[-1][0]
    first, last = top-slow["firstCamera"], top-slow["lastCamera"]
    if not (120 < first and last-first == 59 and last <= 600):
        raise ValueError("Slowest section moved outside the reverse diner segment")
    keys = [(1, *source[0][1:])] + [(top-i, eye, target) for i,eye,target in source]
    return cameras(keys), first, last, slow


def describe(path, first, last):
    t = read(path/"timing.json")
    features = t["renderFeatures"]["frames"][first-1:last]
    if [s["frame"] for s in features] != list(range(first, last+1)):
        raise ValueError("Missing render statistics")
    result = {}
    for kind, keys in (("cpu", CPU), ("gpu", GPU)):
        events = read(path/f"timing.json.{kind}.trace.json")["traceEvents"]
        totals = defaultdict(float)
        seen = set()
        for e in events:
            if e.get("ph") != "X" or e["name"] not in keys:
                continue
            frame = e["args"]["frame"]
            if first <= frame <= last:
                if e["name"] == keys[0]:
                    seen.add(frame)
                totals[e["name"]] += e["dur"]/1000
        if len(seen) != last-first+1:
            raise ValueError("Incomplete frame trace")
        result[kind] = {k: totals[k]/len(seen) for k in keys}
        if kind == "cpu":
            times = {e["args"]["frame"]: (e["ts"]+e["dur"])/1000 for e in events
                     if e.get("ph") == "X" and e["name"] == "Present"}
            result["elapsedMs"] = times[last]-times[first-1]
    result.update(regions=[s["activeRegions"] for s in features],
                  visible=mean(s["visiblePrimitives"] for s in features),
                  draws=mean(s["surfaceDrawCalls"] for s in features), monitor=inspect(path),
                  trace=digest(path/"timing.json"), cpuFile=digest(path/"timing.json.cpu.trace.json"),
                  gpuFile=digest(path/"timing.json.gpu.trace.json"))
    return result


def compare(before, after, root, gpu=None):
    work = root/"return-leg"
    route, first, last, slow = route_and_window(root/"trips")
    source = work/"cameras.json"
    if gpu is not None:
        work.mkdir(parents=True, exist_ok=False)
        write_json(source, route)
    if (read(source) != route or before == after
            or digest(before/"Game/rendering.json") != digest(after/"Game/rendering.json")):
        raise ValueError("Incorrect diagnostic route or rendering configuration")
    rows = []
    for i,stage in enumerate((before, after, after, before)):
        path = work/str(i)
        if gpu is not None:
            with monitor(path, gpu):
                verify_run(stage, source, path, "3840x2160", False)
        else:
            if not (path/"profile.json").is_file():
                raise ValueError("Missing return trace")
            verify_run(stage, source, path, "3840x2160", False)
        row = describe(path, first, last)
        if gpu is not None:
            print(i, row["elapsedMs"], row["gpu"]["Frame"], flush=True)
        rows.append(row)
    result = dict(separateFromPrimary=True, paced=False, sourceWindow=slow, first=first, last=last,
                  route=digest(source), runs=rows)
    for label, order in (("before",(0,3)), ("after",(1,2))):
        group = dict(submissionsPerSecond=1000*(last-first+1)/mean(rows[i]["elapsedMs"] for i in order))
        for key in ("cpu", "gpu"):
            group[key] = {name:mean(rows[i][key][name] for i in order) for name in rows[0][key]}
        result[label] = group
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("before", "after", "work"):
        parser.add_argument("--"+key, type=Path, required=True)
    parser.add_argument("--monitor-gpu", type=int, required=True)
    args = parser.parse_args()
    if any(v for k,v in os.environ.items() if k.startswith(("ANT_RENDER_", "ANT_D3D12_"))):
        raise ValueError("Clear renderer overrides before profiling")
    root = args.work.resolve(strict=True)
    result = compare(args.before.resolve(strict=True), args.after.resolve(strict=True), root, args.monitor_gpu)
    write_json(root/"return-leg/result.json", result)
    print(result["before"], result["after"])
