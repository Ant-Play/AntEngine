"""Recheck a district hitch, keeping telemetry runs separate from the performance matrix."""
import argparse
import csv
from datetime import datetime
from pathlib import Path
import shutil
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, environment, hidden_process, write_json
from SourceArt.NativeResolution.Measure import read, verify_run
from SourceArt.NativeResolution.FrameExtremes import check_run


def inspect(folder, frame, radius):
    cpu = read(folder/"timing.json.cpu.trace.json")["traceEvents"]
    gpu = read(folder/"timing.json.gpu.trace.json")["traceEvents"]
    ends = {e["args"]["frame"]: (e["ts"]+e["dur"])*.001 for e in cpu
            if e["name"] == "Present" and e.get("ph") == "X"}
    drawn = {}
    for e in gpu:
        if e.get("ph") == "X":
            drawn.setdefault(e["args"]["frame"], {})[e["name"]] = e["dur"]*.001
    region = range(frame-radius, frame+radius+1)
    if min(region) <= 120 or any(i-1 not in ends or i not in ends or i not in drawn for i in region):
        raise ValueError("Window must have complete CPU and GPU traces")
    intervals = {i: ends[i]-ends[i-1] for i in region}
    slow = max(region, key=intervals.get)
    long_gpu = max(region, key=lambda n: drawn[n]["Frame"])
    summary = check_run(folder)
    clock = read(folder/"timing.json")["livePlayerControl"]["clock"]
    return dict(summary, player=read(folder/"profile.json")["exe"], route=read(folder/"profile.json")["route"],
                intervalAtTargetMs=intervals[frame], gpuAtTargetMs=drawn[frame]["Frame"],
                windowPeakFrame=slow, windowMaxMs=intervals[slow],
                windowPeakGpuFrame=long_gpu, windowMaxGpuMs=drawn[long_gpu]["Frame"],
                gpuPasses=drawn[long_gpu], qpc=clock,
                windowWallMs=[ends[frame-radius-1], ends[frame+radius]])


def sample_clock():
    # The player's clock anchor is QPC. Bracket a wall-clock sample using
    # Python's Windows QPC counter and retain the tightest measured pair.
    def pair():
        a = time.perf_counter_ns()
        wall = time.time_ns()
        b = time.perf_counter_ns()
        return b-a, wall-(a+b)//2
    uncertainty, offset = min(pair() for _ in range(10))
    return dict(offsetMs=offset/1e6, bracketMs=uncertainty/1e6)


def telemetry(path, summary, before, after):
    anchor = summary["qpc"]
    start = before["offsetMs"]+1000*anchor["qpcTicks"]/anchor["qpcFrequency"]-anchor["traceWallMs"]
    lo, hi = summary["windowWallMs"]
    with path.open(encoding="utf-8", errors="replace") as stream:
        rows = []
        for row in csv.reader(stream, skipinitialspace=True):
            if len(row) != 9:
                continue
            wall = datetime.strptime(row[0], "%Y/%m/%d %H:%M:%S.%f").timestamp()*1000
            if lo <= wall-start <= hi:
                rows.append(row)
    if not rows or abs(before["offsetMs"]-after["offsetMs"]) > 10:
        raise ValueError("No synchronized telemetry in the frame window")
    def limits(i):
        values = [float(r[i]) for r in rows if r[i] not in ("[N/A]", "N/A", "[Not Supported]")]
        return [min(values), max(values)] if values else None
    return dict(startClock=before, endClock=after, sampleCount=len(rows), states=sorted({r[1] for r in rows}),
                graphicsMHz=limits(2), memoryMHz=limits(3), gpuPercent=limits(4), memoryPercent=limits(5),
                boardWatts=limits(6), temperatureC=limits(7), usedMiB=limits(8), csv=digest(path))


def run(options):
    source = options.source.resolve(strict=True)
    stage = options.stage.resolve(strict=True)
    work = options.work.resolve()
    work.mkdir(parents=True, exist_ok=False)
    profile = read(source/"profile.json")
    if digest(stage/"Manifest.json") != profile["manifest"] or profile["resolution"] != "3840x2160":
        raise ValueError("Use the exact 4K source release")
    route = source.parent/"DistrictCameras.json"
    if digest(route) != profile["route"]:
        raise ValueError("Source camera route differs")
    original = inspect(source, options.frame, options.radius)
    fields = "timestamp,pstate,clocks.current.graphics,clocks.current.memory,utilization.gpu,utilization.memory,power.draw,temperature.gpu,memory.used"
    smi = shutil.which("nvidia-smi.exe")
    if not smi or sys.platform != "win32" or "QueryPerformanceCounter" not in time.get_clock_info("perf_counter").implementation:
        raise ValueError("This probe uses NVIDIA telemetry and a Windows QPC anchor")
    output = dict(frame=options.frame, radius=options.radius, separateFromPrimary=True,
                  original=original, manifest=profile["manifest"], fields=fields.split(","), samples=[])
    for index in range(options.runs):
        target = work/str(index)
        path = work/f"gpu-{index}.csv"
        before = sample_clock()
        with path.open("wb") as stream:
            proc = subprocess.Popen([smi, "--query-gpu="+fields, "--format=csv,noheader,nounits",
                                     "--loop-ms=60", "--id="+options.gpu],
                                    stdout=stream, stderr=subprocess.STDOUT, cwd=work,
                                    env=environment(work), **hidden_process())
            try:
                verify_run(stage, route, target, "3840x2160", False)
            finally:
                if proc.poll() is None:
                    proc.terminate()
                proc.wait(10)
        after = sample_clock()
        measured = inspect(target, options.frame, options.radius)
        measured["telemetry"] = telemetry(path, measured, before, after)
        output["samples"].append(measured)
        write_json(work/"replay.json", output)
        print(index, measured["windowMaxMs"], measured["windowMaxGpuMs"], measured["worstInterval"]["intervalMs"],
              measured["telemetry"]["graphicsMHz"], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("stage", "source", "work"):
        parser.add_argument("--"+name, required=True, type=Path)
    parser.add_argument("--frame", required=True, type=int)
    parser.add_argument("--radius", type=int, default=20)
    parser.add_argument("--gpu", default="0")
    parser.add_argument("--runs", type=int, default=3)
    opt = parser.parse_args()
    if opt.radius < 0 or opt.runs < 1:
        parser.error("Use a nonnegative radius and at least one run")
    run(opt)
