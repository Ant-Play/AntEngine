"""Measure real player Present intervals on a fixed town camera route without GPU trace or image readback."""

import argparse
import csv
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys
import time
import uuid

from PrepareArt import background_player, hidden_process, digest, environment, write_json
from VerifyTown import runtime_result


def distribution(intervals_us):
    ms = sorted(us / 1000.0 for us in intervals_us)
    if not ms or ms[0] <= 0:
        raise ValueError("Expected positive completed Present intervals")

    def percentile(fraction):
        index = (len(ms) - 1) * fraction
        low = math.floor(index)
        return ms[low] + (ms[math.ceil(index)] - ms[low]) * (index - low)

    slowest = ms[-math.ceil(len(ms) / 100):]
    return {"intervals": len(ms), "meanFps": 1000 / statistics.mean(ms),
            "onePercentLowFps": 1000 / statistics.mean(slowest), "p50Ms": percentile(.50),
            "p95Ms": percentile(.95), "p99Ms": percentile(.99), "maxMs": ms[-1],
            "over33_33ms": sum(x > 1000 / 30 for x in ms), "over50ms": sum(x > 50 for x in ms),
            "over100ms": sum(x > 100 for x in ms)}


def hidden_client_size(process):
    """Read the test player's real client area without activating, moving or showing its window."""
    import ctypes
    from ctypes import wintypes
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tests/Integration"))
    from VerifyRepairStationWindow import Windows
    windows = Windows()
    api = windows.api
    api.GetForegroundWindow.restype = wintypes.HWND
    deadline = time.monotonic() + 90
    while process.poll() is None and time.monotonic() < deadline:
        hwnd = windows.find_game_window(process.pid, include_hidden=True)
        if hwnd:
            if api.IsWindowVisible(hwnd) or api.GetForegroundWindow() == hwnd:
                raise RuntimeError("Benchmark window must remain hidden")
            area = wintypes.RECT()
            if api.GetClientRect(hwnd, ctypes.byref(area)) and area.right and area.bottom:
                return area.right, area.bottom
        time.sleep(.05)
    raise RuntimeError("Could not confirm the hidden player size")


def measure(stage, route, work, resolution, mode, frames, warmup, compact, wait_regions=False):
    # Retain the old positional argument for callers that used compact-window.
    # Even those callers must never position, reveal or activate a benchmark window.
    work.mkdir(parents=True)
    write_json(work / "settings.json", {"version": 1, "volume": 0})
    csv_file = work / "present.csv"
    cmd = [stage / "AntRuntime.exe", "--rhi=d3d12", f"--frames={frames}", f"--resolution={resolution}",
           "--uncapped" if mode == "uncapped" else "--present-hz=60", "--region-route=" + str(route),
           "--frame-times=" + str(csv_file), "--log=" + str(work / "player.log"), "--save=" + str(work / "slot.json")]
    cmd = background_player(cmd)
    if wait_regions:
        cmd.append("--wait-regions")
    log = work / "runtime.log"
    verified_size = None
    with log.open("wb") as output:
        process = subprocess.Popen(cmd, cwd=work, env=environment(work), **hidden_process(),
                                   stdout=output, stderr=subprocess.STDOUT)
        try:
            if os.name == "nt":
                verified_size = hidden_client_size(process)
            process.wait(timeout=max(120, frames / 10))
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    if process.returncode:
        raise RuntimeError(f"Player returned {process.returncode}; see {log}")
    receipt = runtime_result(log)
    if not receipt["success"] or receipt["presented"] != frames:
        raise RuntimeError(f"Incomplete player run at {work}")
    if verified_size:
        changes = [(size, int(frame)) for size, frame in re.findall(r"Window size=(\d+x\d+) presented=(\d+)",
                   (work / "player.log").read_text(encoding="utf-8"))]
        if (verified_size != tuple(map(int, resolution.split("x"))) or
                any(size != resolution for size, frame in changes if frame >= warmup) or
                (changes and changes[-1][0] != resolution)):
            raise RuntimeError(f"Client pixels changed from the requested {resolution} at {work}: {changes}")
    with csv_file.open(encoding="utf-8", newline="") as source:
        rows = list(csv.DictReader(source))
    steady = [row for row in rows if int(row['frame']) > warmup]
    if ([int(row['frame']) for row in steady] != list(range(warmup + 1, frames + 1)) or
            not rows or rows[0]['interval_us'] or any(not row['interval_us'] for row in steady)):
        raise RuntimeError(f"Missing accepted presents or a suspension during the measured interval at {work}")
    # Keep the original intervals, including the first stationary camera key.
    # Correlate against the actual presented light-set changes, never fixed frame
    # numbers. A first-present change has no previous interval and is recorded as null.
    periods = {int(r["frame"]): float(r["interval_us"]) for r in rows if r["interval_us"]}
    changes_at_present = []
    for frame, regions, direct, indirect in re.findall(
            r"Local lights changed presented=(\d+) regions=(\d+) authored=\d+ extra=\d+ direct=(\d+) gi=(\d+)",
            (work / "player.log").read_text(encoding="utf-8", errors="replace")):
        number = int(frame)
        sample = periods.get(number)
        changes_at_present.append({"frame": number, "regions": int(regions),
                                   "direct": int(direct), "gi": int(indirect),
                                   "intervalMs": sample / 1000 if sample is not None else None,
                                   "neighborMaxMs": max((periods[i] / 1000 for i in range(number-2, number+3)
                                                         if i in periods), default=None)})
    settings = receipt["presentMode"]
    if settings["vsync"] or settings["uncapped"] != (mode == "uncapped") or settings["presentHz"] != (60 if mode == "capped" else 0):
        raise RuntimeError(f"Unexpected frame pacing settings: {settings}")
    intervals = [float(row["interval_us"]) for row in steady]
    result = {"hidden": True, "steady": distribution(intervals), "allAfterFirst": distribution([float(r["interval_us"]) for r in rows if r['interval_us']]),
              "acceptedPresentCount": len(rows),
              "presentMode": settings, "csv": csv_file.relative_to(work.parent.parent).as_posix()}
    result["lightMembership"] = changes_at_present
    result["secondFrameMs"] = periods[2] / 1000 if 2 in periods else None
    opening = [t for i, t in periods.items() if i <= warmup]
    result["opening"] = distribution(opening) if opening else None
    if verified_size:
        result["verifiedClientPixels"] = list(verified_size)
        result["resizeEvents"] = [{"pixels": size, "presented": frame} for size, frame in changes]
    write_json(work / "measurement.json", result)
    return result, intervals


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("--route", type=Path, default=Path(__file__).resolve().parent / "Acceptance/TownCadenceCameras.json")
    parser.add_argument("--resolutions", nargs="+", default=["1920x1080", "3840x2126"])
    parser.add_argument("--modes", nargs="+", choices=("capped", "uncapped"), default=["capped", "uncapped"])
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--warmup", type=int, default=120)
    parser.add_argument("--compact-window", action="store_true", help="Deprecated. The benchmark always runs hidden at the requested resolution.")
    parser.add_argument("--wait-regions", action="store_true", help="Wait for requested regions before rendering each camera view")
    args = parser.parse_args()
    stage, route, work = args.stage.resolve(strict=True), args.route.resolve(strict=True), args.work.resolve()
    frames = json.loads(route.read_text(encoding="utf-8-sig"))["Keys"][-1]["Frame"]
    if args.repeats < 1 or not 1 <= args.warmup < frames:
        parser.error("repeats must be positive and warmup must leave at least one interval")
    if args.compact_window:
        print("Ignoring legacy --compact-window. The game stays hidden.", file=sys.stderr)
    if work.exists() and any(work.iterdir()):
        work = work / ("run-" + uuid.uuid4().hex[:12])
    data = {"executableSHA256": digest(stage / "AntRuntime.exe"), "manifestSHA256": digest(stage / "Manifest.json"),
            "routeSHA256": digest(route), "presentedPerRun": frames, "warmupFrames": args.warmup,
            "compactWindow": False, "hidden": True, "waitForRegions": args.wait_regions,
            "metric": "CPU steady-clock time between successful Present returns",
            "onePercentLow": "1000 divided by the mean of the slowest 1% of intervals in milliseconds", "cases": {}}
    samples = {}
    cases = [(res, mode) for res in args.resolutions for mode in args.modes]
    for attempt in range(args.repeats):
        for res, mode in (cases if attempt % 2 == 0 else reversed(cases)):
            label = f"{res}-{mode}"
            result, intervals = measure(stage, route, work / label / f"run-{attempt+1}", res, mode,
                                        frames, args.warmup, False, args.wait_regions)
            case = data["cases"].setdefault(label, {"runs": []})
            case["runs"].append(result)
            samples.setdefault(label, []).extend(intervals)
            case["allRuns"] = distribution(samples[label])
            write_json(work / "results.json", data)
            print(f"{label}, run {attempt+1}: {result['steady']['meanFps']:.1f} FPS, P99 {result['steady']['p99Ms']:.2f} ms", flush=True)
    print(work / "results.json", flush=True)


if __name__ == "__main__":
    main()
