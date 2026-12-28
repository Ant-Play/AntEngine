"""Keep both district transitions within the runtime's detailed trace window."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, write_json
from SourceArt.FoundryWalk.District import KEYS, cameras
from SourceArt.NativeResolution.Measure import read, verify_run


def inspect(path):
    timing = read(path/"timing.json")
    spans = {}
    for event in read(path/"timing.json.cpu.trace.json")["traceEvents"]:
        if event.get("cat") == "cpu-steady-clock" and event.get("ph") == "X":
            spans.setdefault(event["args"]["frame"], []).append(event)
    marks = [(e["frame"], len(e["active"])) for e in timing["additiveRegionChanges"] if e["presented"]]
    if not marks or max(v for _,v in marks) != 3 or marks[-1][1] != 2:
        raise ValueError("Missed district transition")
    entry = next(t for t,v in marks if v == 3)
    exit_frame = marks[-1][0]

    def end(frame):
        present, = [e for e in spans[frame] if e["name"] == "Present"]
        return present["ts"] + present["dur"]

    def worst(low, high):
        stamps = [(end(i) - end(i-1), i) for i in range(max(low,2), min(high,max(spans))+1)]
        elapsed, frame = max(stamps)
        entries = sorted(((e["dur"], e["name"]) for e in spans[frame] if e["dur"] >= 200), reverse=True)
        return dict(frame=frame, intervalMs=round(elapsed/1000, 3),
                    scopesMs=[(scope, round(d/1000, 3)) for d,scope in entries[:16]])
    return dict(changes=marks, enter=worst(entry-1,entry+3),
                afterEntry=worst(entry+4,entry+33), leave=worst(exit_frame-1,exit_frame+4))


def run(before, after, work):
    work.mkdir(parents=True, exist_ok=True)
    route = work/"route.json"
    clipped = [(f-479, p, aim) for f,p,aim in KEYS if 480 <= f <= 1076]
    if clipped[0][0] != 1 or clipped[-1][0] > 600:
        raise ValueError("Keep a complete CPU trace")
    write_json(route,cameras(clipped))
    data = dict(route=digest(route), firstOriginalFrame=480, lastOriginalFrame=1076,
                waitRegions=False, hidden=True, samples=[])
    for name, stage in (("before", before), ("after", after)):
        loc = work/name
        verify_run(stage, route, loc, "2560x1440", False)
        sample = inspect(loc)
        sample["manifest"] = digest(stage/"Manifest.json")
        data["samples"].append(sample)
        print(name, sample["changes"], flush=True)
        for event in ("enter","afterEntry","leave"):
            row = sample[event]
            print(event,row["frame"],row["intervalMs"],row["scopesMs"][:5],flush=True)
    write_json(work/"transitions.json", data)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("before","after","work"):
        p.add_argument("--"+name, type=Path, required=True)
    args = p.parse_args()
    run(args.before.resolve(strict=True), args.after.resolve(strict=True), args.work.resolve())
