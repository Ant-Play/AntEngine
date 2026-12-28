"""Replay an observed slow return on its entire district route, outside the ABBA groups."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, write_json
from SourceArt.NativeResolution.Measure import read, verify_run
from SourceArt.NativeResolution.AdapterMonitor import inspect, monitor
from SourceArt.NativeResolution.FrameExtremes import check_run


def verify_replays(root, stage):
    """Link optional reproductions to the exact source run and keep them out of the timing groups."""
    sources = {}
    release = root/"release-case"
    for i, case in enumerate(read(release/"release.json")["cases"]):
        if not case["inline"]:
            sources[case["trace"]] = (release/str(i), release/"route.json")
    for group in ("matrix", "recheck"):
        for summary in (root/group/"district").glob("*/summary.json"):
            for i in (1, 2):
                trace = read(summary)["runs"][i]["trace"]
                sources[trace] = (summary.parent/str(i), summary.parent/"DistrictCameras.json")
    verified = {}
    for path in sorted(root.glob("replay-*/replay.json")):
        data = read(path)
        original, route = sources[data["original"]["timing"]]
        if (not data["separateFromPrimary"] or not data["extra"] or data["route"] != digest(route)
                or data["manifest"] != digest(stage/"Manifest.json") or data["original"] != check_run(original)):
            raise ValueError(f"Unidentified replay at {path}")
        src = read(original/"profile.json")
        for i, row in enumerate(data["extra"]):
            folder = path.parent/str(i)
            profile = read(folder/"profile.json")
            verify_run(stage, route, folder, data["resolution"], False)
            if (profile["resolution"] != src["resolution"] or profile["adapter"] != src["adapter"]
                    or row["telemetry"] != inspect(folder)):
                raise ValueError(f"Different profile at {folder}")
            # The optional node counters are experimental. Only bind their
            # input file. A missing adapter-wide counter cannot prove contention.
            extra = row.pop("observer", None)
            if extra and extra["valid"]:
                if extra["sampleFile"] != digest(folder/"nodes.csv"):
                    raise ValueError(f"Node counter input changed at {folder}")
            if row != dict(**check_run(folder), telemetry=row["telemetry"]):
                raise ValueError(f"Different timing at {folder}")
        verified[path.parent.name] = dict(**data, source=original.relative_to(root).as_posix(), sha256=digest(path))
    return verified


def run(args):
    source = args.source.resolve(strict=True)
    stage = args.stage.resolve(strict=True)
    work = args.work.resolve()
    profile = read(source/"profile.json")
    route = args.route.resolve(strict=True) if args.route else source.parent/"DistrictCameras.json"
    if (profile["waitRegions"] or profile["manifest"] != digest(stage/"Manifest.json")
            or profile["route"] != digest(route) or profile["exe"] != digest(stage/"AntRuntime.exe")
            or profile["shaders"] != digest(stage/"Shaders/AntBuiltin.ashlib")
            or profile["frames"] != read(route)["Keys"][-1]["Frame"]):
        raise ValueError("Different release or district route")
    work.mkdir(parents=True, exist_ok=True)
    result = dict(separateFromPrimary=True, original=check_run(source), route=digest(route),
                  manifest=profile["manifest"], resolution=profile["resolution"], extra=[])
    for index in range(args.runs):
        folder = work/str(index)
        with monitor(folder, args.gpu):
            verify_run(stage, route, folder, profile["resolution"], False)
        sample = check_run(folder)
        sample["telemetry"] = inspect(folder)
        result["extra"].append(sample)
        print(index, sample["worstInterval"]["frame"], sample["worstInterval"]["intervalMs"],
              sample["worstGpu"]["gpuMs"], flush=True)
    write_json(work/"replay.json", result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("stage", "source", "work"):
        parser.add_argument("--"+name, type=Path, required=True)
    parser.add_argument("--route", type=Path, help="Alternate streaming route from the original recording")
    parser.add_argument("--gpu", type=int, default=0)
    parser.add_argument("--runs", type=int, default=2)
    options = parser.parse_args()
    if options.runs < 1:
        parser.error("Specify at least one run")
    run(options)
