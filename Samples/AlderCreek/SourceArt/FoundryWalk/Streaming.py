"""Repeat the full district traverse using normal, nonblocking region preparation."""
import argparse
from pathlib import Path
from statistics import mean
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from SourceArt.FoundryWalk.District import KEYS, cameras, measure
from SourceArt.FoundryWalk.Compare import compare, read
from PrepareArt import digest, write_json


def worst_frames(state):
    fields = ("frame", "presentIntervalMs", "sceneSyncMs", "streamPumpMs", "drawPacketMs",
              "recordMs", "cpuToSubmitMs", "gpuMs")
    return [{k: x[k] for k in fields} for x in state["longestPresentIntervals"] if x["frame"] > 120]


def traversal(before, after, work):
    route = work / "DistrictCameras.json"
    write_json(route, cameras(KEYS))
    logs = []
    samples = []
    for i, stage in enumerate((before, after, after, before)):
        folder = work / str(i)
        rec = measure(stage, route, folder, wait_regions=False)
        logs.append(folder)
        state = read(folder / "timing.json")
        changes = [dict(frame=r["frame"], regions=r["active"],
                        presentMs=r["presented"]["presentIntervalMs"],
                        pumpMs=r["presented"]["streamPumpMs"],
                        syncMs=r["presented"]["sceneSyncMs"])
                   for r in state["additiveRegionChanges"] if r["presented"]]
        peak = max(len(r["regions"]) for r in changes)
        if peak != 3 or len(changes[-1]["regions"]) != 2:
            raise ValueError(f"Expected to enter and exit Cedar Heights during {folder}")
        samples.append(dict(manifest=rec["manifest"], overall=rec["submission"],
                            transitions=changes, worst=worst_frames(state)))
        print("Nonblocking", i, [(row["frame"], len(row["regions"])) for row in changes], flush=True)
    costs = compare(logs)
    summary = [round(mean(samples[j]["overall"][key] for j in indices), 3)
               for indices in ((0, 3), (1, 2)) for key in ("p50Ms", "p95Ms")]
    result = dict(route=digest(route), waitRegions=False, hidden=True, warmup=120,
                  framesPerRun=KEYS[-1][0], columns=costs["fields"], overallMs=summary,
                  costs=costs, samples=samples)
    write_json(work / "streaming.json", result)
    print("Nonblocking interval percentiles", summary, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, required=True)
    parser.add_argument("--after", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    traversal(args.before.resolve(strict=True), args.after.resolve(strict=True), args.work.resolve())
