"""One 4K player, five return trips through the streamed district, no resets between trips."""
import argparse
import os
from pathlib import Path
import sys

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from PrepareArt import environment, run, digest, write_json
from VerifyTown import runtime_result
from SourceArt.FoundryWalk.District import KEYS, cameras
from SourceArt.NativeResolution.Cadence import START, HZ, intervals, summary, read
from SourceArt.NativeResolution.AdapterMonitor import monitor, inspect

TRIPS = 5
SIZE = "3840x2160"


def shuttle():
    source = cameras(KEYS)["Keys"]
    length = source[-1]["Frame"]
    # Repeat the exact endpoint at each reversal. Do not teleport back to the entrance.
    track = []
    for i in range(2*TRIPS):
        for key in (reversed(source) if i%2 else source):
            index = key["Frame"]
            frame = i*length + (length+1-index if i%2 else index)
            track.append(dict(key, Frame=frame))
    return dict(Version=1, Keys=track), length


def record(stage, folder):
    return dict(resolution=SIZE, hz=HZ, route=digest(folder/"route.json"), manifest=digest(stage/"Manifest.json"),
                exe=digest(stage/"AntRuntime.exe"), shaders=digest(stage/"Shaders/AntBuiltin.ashlib"),
                timing=digest(folder/"timing.json"), cpu=digest(folder/"timing.json.cpu.trace.json"),
                log=digest(folder/"run.log"))


def check(stage, folder):
    route, length = shuttle()
    data = read(folder/"timing.json")
    receipt = runtime_result(folder/"run.log")
    features, mode = data["renderFeatures"], data["mode"]
    count = length*TRIPS*2
    if (not receipt["success"] or receipt["presented"] != count or receipt["presentMode"]["uncapped"]
            or record(stage, folder) != read(folder/"profile.json") or route != read(folder/"route.json")
            or data["rhi"] != "d3d12" or not data["success"] or data["overall"]["submittedFrames"] != count
            or not mode["paced"] or mode["presentHz"] != HZ
            or any(mode[k] for k in ("vsync", "syntheticDeltaHz", "validation", "frameReadback"))
            or any((mode[k+"Width"], mode[k+"Height"]) != (3840,2160) for k in ("requested","lastRender"))
            or not all(features[k] for k in ("vg", "vt", "vsm", "gi"))
            or data["droppedAdditiveRegionChanges"]):
        raise ValueError("Incomplete streamed round trip")
    values = intervals(folder, data, True)
    changes = [dict(frame=item["presented"]["frame"], active=len(item["active"]))
               for item in data["additiveRegionChanges"] if item["presented"]]
    trips = []
    for i in range(TRIPS):
        lo, hi = max(2*i*length, START), 2*(i+1)*length
        trip = values[lo-START:hi-START]
        samples = [s for s in features["frames"] if lo < s["frame"] <= hi]
        if not samples or any(s["virtualResources"]["streamFailedPages"] or
                              s["transientPool"]["reservedBytes"] > s["transientPool"]["budgetBytes"]
                              for s in samples):
            raise ValueError(f"Invalid memory or streamer in trip {i+1}")
        transitions = [s for s in changes if i*2*length < s["frame"] <= hi]
        if not transitions or max(s["active"] for s in transitions) < 3 or transitions[-1]["active"] >= 3:
            raise ValueError(f"Missing region entry or exit in trip {i+1}")
        trips.append(dict(first=lo+1, last=hi, **summary([trip], True),
                          worstFrame=lo+1+trip.index(max(trip)), changes=transitions, samples=len(samples),
                          peakDxgiBytes=max(v["dxgiLocalBytes"] for v in samples),
                          lastDxgiBytes=samples[-1]["dxgiLocalBytes"], lastFrame=samples[-1]["frame"],
                          release=samples[-1]["resourceReleases"], transient=samples[-1]["transientPool"]))
    return dict(**record(stage, folder), frames=count, warmup=START, trips=trips,
                adapter=data["adapter"], driver=data["driver"], accepted=data["overall"]["acceptedPresents"],
                settings={k:v for k,v in features.items() if k != "frames"}, processMemory=data["processMemory"],
                monitor=inspect(folder), timingStats=summary([values], True),
                worstFrame=START+1+values.index(max(values)), droppedStreamEvents=data["droppedAssetStreamEvents"])


def slowest_views(folder, trips):
    """Keep the actual scene and direction for the slowest sustained 60 submissions per trip."""
    from statistics import mean
    _, span = shuttle()
    data = read(folder/"timing.json")
    times = data["submissionClock"]["returnWallMs"]
    def camera(frame):
        local = (frame-1) % (span*2) + 1
        return local if local <= span else 2*span+1-local
    result = []
    for trip in trips:
        elapsed, end = max((times[i-1]-times[i-61], i) for i in range(trip["first"]+59, trip["last"]+1))
        start = end-59
        samples = [s for s in data["renderFeatures"]["frames"] if start <= s["frame"] <= end]
        if not samples or abs(60000/elapsed-trip["slowest60PerSecond"]) > .001:
            raise ValueError("Incorrect slowest window")
        result.append(dict(start=start, end=end, firstCamera=camera(start), lastCamera=camera(end),
                           samples=len(samples), regions=sorted({s["activeRegions"] for s in samples}),
                           visible=mean(s["visiblePrimitives"] for s in samples),
                           surfaceDraws=mean(s["surfaceDrawCalls"] for s in samples),
                           geometry=mean(s["virtualResources"]["geometrySelectedTriangles"] for s in samples),
                           localFaces=mean(s["localShadows"]["renderedFaces"] for s in samples)))
    return result


def play(stage, folder, gpu):
    folder.mkdir(exist_ok=False, parents=True)
    route,length = shuttle()
    write_json(folder/"route.json", route)
    write_json(folder/"settings.json", dict(version=1, volume=0))
    with monitor(folder, gpu):
        run([stage/"AntRuntime.exe", "--rhi=d3d12", "--render-hidden", f"--present-hz={HZ}",
             f"--frames={length*TRIPS*2}", "--resolution="+SIZE, "--region-route="+str(folder/"route.json"),
             "--log="+str(folder/"player.log"), "--save="+str(folder/"slot.json"),
             "--timings="+str(folder/"timing.json")], folder/"run.log", folder, environment(folder))
        write_json(folder/"profile.json", record(stage, folder))
    result = check(stage, folder)
    write_json(folder/"summary.json", result)
    print(result["timingStats"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("stage", "work"):
        parser.add_argument("--"+key, type=Path, required=True)
    parser.add_argument("--monitor-gpu", type=int, required=True)
    options = parser.parse_args()
    if any(v for k,v in os.environ.items() if k.startswith(("ANT_RENDER_", "ANT_D3D12_"))):
        raise ValueError("Clear renderer overrides before profiling")
    play(options.stage.resolve(strict=True), options.work.resolve(), options.monitor_gpu)
