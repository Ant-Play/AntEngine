"""Repeat the 4K diner pass, keeping both the original result and the diagnostic samples."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, write_json
from SourceArt.FoundryWalk.District import KEYS, cameras
from SourceArt.NativeResolution.Measure import read, verify_run


def describe(loc, first, key):
    t = read(loc/"timing.json")
    stats = t["overall"]
    window = [(x["frame"]+first-1, x["presentIntervalMs"], x["fenceWaitMs"])
              for x in t["longestPresentIntervals"] if x["frame"]>120]
    row = dict(label=key, originalFrameAtStart=first, frames=stats["submittedFrames"],
               intervals=stats["metrics"]["presentInterval"]["samples"],
               maxMs=stats["metrics"]["presentInterval"]["maxMs"],
               p95Ms=stats["metrics"]["presentInterval"]["p95Ms"],
               maxGpuMs=stats["metrics"]["gpuFrame"]["maxMs"],
               maxFenceWaitMs=stats["metrics"]["fenceWait"]["maxMs"],
               above50=stats["budgetMisses"]["presentIntervalOver50Ms"],
               above100=stats["budgetMisses"]["presentIntervalOver100Ms"],
               peakLocalBytes=stats["dxgiMemory"]["peakLocalBytes"],
               retainedSlowIntervals=window, trace=digest(loc/"timing.json"))
    if first == 480:
        # 750..805 covers the CPU wait and the immediately preceding GPU submissions.
        events = read(loc/"timing.json.gpu.trace.json")["traceEvents"]
        samples = [x["dur"]/1000 for x in events if x.get("name")=="Frame" and "dur" in x and
                   750 <= x["args"]["frame"]+first-1 <= 805]
        cpu = read(loc/"timing.json.cpu.trace.json")["traceEvents"]
        presents = {x["args"]["frame"]+first-1: x["ts"]+x["dur"] for x in cpu
                    if x.get("name")=="Present" and "dur" in x}
        dt = [(presents[f]-presents[f-1])/1000 for f in range(750,806)]
        if len(samples) != len(dt):
            raise ValueError("Missing GPU events in replay window")
        row.update(window=[750,805], targetFrame=778, targetMs=dt[28],
                   windowWorstMs=max(dt), windowGpuWorstMs=max(samples))
    print(key,first,round(row["maxMs"],2),round(row["maxFenceWaitMs"],2),
          round(row.get("windowWorstMs",0),2),row["above100"],flush=True)
    return row


def run(before, after, root):
    work = root/"spike"
    work.mkdir(parents=True, exist_ok=True)
    original = root/"recheck/district/2160/2"
    cases = [describe(original, 1, "original")]
    for i, (tag, stage, first) in enumerate((("R28",before,480), ("R29",after,480),
                                            ("R29",after,480), ("R28",before,480), ("R29",after,1))):
        route = work/f"path-{first}.json"
        keys = KEYS if first == 1 else [(f-479,p,q) for f,p,q in KEYS if 480 <= f <= 1076]
        write_json(route,cameras(keys))
        if first == 1 and digest(route) != read(original/"profile.json")["route"]:
            raise ValueError("Original route changed")
        loc = work/str(i)
        verify_run(stage, route, loc, "3840x2160", False)
        item = describe(loc,first,tag)
        item.update(player=digest(stage/"AntRuntime.exe"), manifest=digest(stage/"Manifest.json"), route=digest(route))
        cases.append(item)
    write_json(work/"replay.json",dict(width=3840,height=2160, cases=cases, separateFromPrimary=True))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("before","after","work"):
        parser.add_argument("--"+name,type=Path,required=True)
    opts = parser.parse_args()
    run(opts.before.resolve(strict=True),opts.after.resolve(strict=True),opts.work.resolve(strict=True))
