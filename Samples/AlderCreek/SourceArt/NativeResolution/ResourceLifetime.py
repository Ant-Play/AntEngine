"""Inspect submission, fence-safe resource release and geometry warmup on the district route."""
import argparse
import os
from pathlib import Path
from statistics import mean
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, write_json
from SourceArt.FoundryWalk.District import KEYS, cameras
from SourceArt.NativeResolution.Crossing import inspect
from SourceArt.NativeResolution.Measure import read, verify_run

INLINE = "ANT_D3D12_INLINE_RELEASE"


def diagnostics(location):
    timing = read(location / "timing.json")
    sample = inspect(location)
    frames = timing["renderFeatures"]["frames"]
    if not timing["success"] or len(frames) != 597 or timing["overall"]["submittedFrames"] != len(frames):
        raise ValueError(f"Incomplete district trace at {location}")
    enter = next(f for f, n in sample["changes"] if n == 3)
    leave = sample["changes"][-1][0]
    durations = {}
    for e in read(location / "timing.json.cpu.trace.json")["traceEvents"]:
        if e.get("cat") == "cpu-steady-clock" and e.get("ph") == "X":
            row = durations.setdefault(e["args"]["frame"], {})
            row[e["name"]] = row.get(e["name"], 0) + e["dur"]/1000
    lights = [f["localLights"]["directSubmitted"] for f in frames]
    if any(f["gi"]["localLightCount"] != n for f, n in zip(frames, lights)):
        raise ValueError("A transition changed only one lighting path")

    def peak(name, first, last):
        return round(max(durations[i].get(name,0.) for i in range(first,last+1)), 4)

    data = frames[enter-1]["virtualResources"]
    result = dict(enterFrame=enter, leaveFrame=leave, entryTables=data["geometryTablesCreated"],
                  entryDrawSetupMs=peak("Prepare.VirtualDraws", enter, enter),
                  enterWorstMs=sample["enter"]["intervalMs"], leaveWorstMs=sample["leave"]["intervalMs"],
                  leaveSubmitMs=peak("SubmitGraphics",leave-1,leave+4),
                  next30WorstMs=peak("RuntimeFrame",leave+5,leave+34),
                  lights=sorted(set(lights)), trace=digest(location/"timing.json"),
                  cpu=digest(location/"timing.json.cpu.trace.json"))
    if "resourceReleases" in frames[-1]:
        stats = [f["resourceReleases"] for f in frames]
        for i, row in enumerate(stats):
            if row["completed"] > row["dispatched"] or (i and any(
                    row[k] < stats[i-1][k] for k in ("dispatched","completed","inline","workerMs"))):
                raise ValueError("Impossible worker counters")
        end = frames[-1]["virtualResources"]
        result.update(releases=stats[-1], geometryPrimed=end["geometryTablesPrimed"],
                      geometryAdopted=end["geometryTableWarmHits"], geometryBytes=end["geometryPrimeUploadBytes"],
                      exitReleases=[dict(frame=f, **stats[f-1]) for f in range(leave-1,leave+5)])
    return result


def audit(stage, work):
    if INLINE in os.environ:
        raise ValueError("Start without a release mode override")
    work.mkdir(parents=True, exist_ok=False)
    route = work/"route.json"
    write_json(route, cameras([(f-479, pos, target) for f, pos, target in KEYS if 480 <= f <= 1076]))
    checks = []
    for i, inline in enumerate((True, False, False, True)):
        try:
            if inline:
                os.environ[INLINE] = "1"
            folder = work/str(i)
            verify_run(stage, route, folder, "2560x1440", False)
        finally:
            os.environ.pop(INLINE, None)
        details = diagnostics(folder)
        stats = details["releases"]
        if (not stats["peakBatch"] or bool(stats["dispatched"]) == inline or
                details["geometryAdopted"] > details["geometryPrimed"]):
            raise ValueError("The requested control path was not exercised")
        checks.append(dict(inline=inline, **details))
        print(i, "inline" if inline else "worker", details["leaveSubmitMs"], details["leaveWorstMs"],
              details["next30WorstMs"], stats["peakBatch"], flush=True)
    result = dict(player=digest(stage/"AntRuntime.exe"), manifest=digest(stage/"Manifest.json"),
                  route=digest(route), cases=checks)
    for name, inline in (("inline", True), ("worker", False)):
        result[name] = {key: round(mean(c[key] for c in checks if c["inline"] == inline),4)
                        for key in ("leaveSubmitMs", "leaveWorstMs", "next30WorstMs")}
    write_json(work/"release.json", result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    options = parser.parse_args()
    audit(options.stage.resolve(strict=True), options.work.resolve())
