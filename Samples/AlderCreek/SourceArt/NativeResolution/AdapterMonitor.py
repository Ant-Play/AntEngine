"""Record one adapter trace per native 4K run. Account for QPC and wall-clock alignment."""
from contextlib import contextmanager
import csv
from datetime import datetime
from pathlib import Path
import shutil
import subprocess
import sys
import time

from PrepareArt import digest, environment, hidden_process, write_json
from SourceArt.NativeResolution.Measure import read
from SourceArt.NativeResolution.QueueReplay import sample_clock

FIELDS = "timestamp,pstate,clocks.current.graphics,clocks.current.memory,utilization.gpu,utilization.memory,power.draw,temperature.gpu,memory.used"


@contextmanager
def monitor(folder, gpu):
    smi = shutil.which("nvidia-smi.exe")
    if not smi or sys.platform != "win32" or "QueryPerformanceCounter" not in time.get_clock_info("perf_counter").implementation:
        raise ValueError("NVIDIA monitoring requires nvidia-smi and the Windows QPC clock")
    output = folder.parent/("adapter-"+folder.name)
    output.mkdir(exist_ok=True)
    log = output/"gpu.csv"
    before = sample_clock()
    with log.open("wb") as stream:
        proc = subprocess.Popen([smi, "--query-gpu="+FIELDS, "--format=csv,noheader,nounits",
                                 "--loop-ms=60", "--id="+str(gpu)], stdout=stream, stderr=subprocess.STDOUT,
                                cwd=output, env=environment(output), **hidden_process())
        try:
            yield
        finally:
            if proc.poll() is None:
                proc.terminate()
            proc.wait(10)
    after = sample_clock()
    write_json(output/"clock.json", dict(gpu=gpu, before=before, after=after, csv=digest(log),
               profile=digest(folder/"profile.json"), fields=FIELDS.split(",")))


def inspect(folder):
    output = folder.parent/("adapter-"+folder.name)
    csv_path = output/"gpu.csv"
    proof = read(output/"clock.json")
    if proof["profile"] != digest(folder/"profile.json") or proof["csv"] != digest(csv_path):
        raise ValueError(f"Different run in {folder}")
    data = read(folder/"timing.json")
    clock = data["livePlayerControl"]["clock"]
    wall = proof["before"]["offsetMs"] + 1000*clock["qpcTicks"]/clock["qpcFrequency"] - clock["traceWallMs"]
    stable = abs(proof["before"]["offsetMs"]-proof["after"]["offsetMs"]) <= 10
    rows = []
    with csv_path.open(encoding="utf-8", errors="replace") as stream:
        for row in csv.reader(stream, skipinitialspace=True):
            if len(row) != 9:
                continue
            try:
                at = datetime.strptime(row[0], "%Y/%m/%d %H:%M:%S.%f").timestamp()*1000
                rows.append(dict(traceMs=round(at-wall, 3), state=row[1], graphicsMHz=float(row[2]),
                                 memoryMHz=float(row[3]), load=float(row[4]), watts=float(row[6]), degrees=float(row[7])))
            except ValueError:
                continue
    if not rows:
        raise ValueError(f"No valid NVIDIA samples in {folder}")
    events = read(folder/"timing.json.cpu.trace.json")["traceEvents"]
    returned = {e["args"]["frame"]: .001*(e["ts"]+e["dur"]) for e in events
                if e.get("ph") == "X" and e.get("name") == "Present"}
    tail = data.get("frameExtremes", {}).get("intervals")
    if tail:
        peak = tail[0]
        frame, duration = peak["frame"], peak["intervalMs"]
        end = peak.get("returnWallMs", returned.get(frame))
    else:
        intervals = [r for r in data["longestPresentIntervals"] if r["frame"] > data["mode"]["warmupFrames"]]
        frame = intervals[0]["frame"] if intervals else None
        duration = intervals[0]["presentIntervalMs"] if intervals else None
        end = returned.get(frame)
    samples = [r for r in rows if end-duration <= r["traceMs"] <= end] if stable and end is not None else []
    return dict(samples=len(rows), stableClock=stable, adapter=proof["gpu"], slowFrame=frame, intervalMs=duration,
                returnMs=end, insideInterval=samples, csv=proof["csv"], clock=digest(output/"clock.json"))
