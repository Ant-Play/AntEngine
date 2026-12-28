"""Compare four uncapped player traces collected on a single route in ABBA order."""
import argparse
import json
import math
from pathlib import Path
from statistics import mean
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import write_json


def read(path):
    return json.loads(path.read_bytes())


def slow_intervals(folder, state, profile):
    # The native log contains only the worst few frame summaries. For complete
    # timelines also find every steady-state interval that missed 30 Hz.
    limit = state["mode"]["traceFrameLimit"]
    if profile["frames"] > limit:
        return dict(complete=False, worst=[{k: r[k] for k in (
            "frame", "presentIntervalMs", "cpuToSubmitMs", "gpuMs", "streamPumpMs", "sceneSyncMs")}
            for r in state["longestPresentIntervals"] if r["frame"] > profile["warmup"]])
    events = read(folder / "timing.json.cpu.trace.json")["traceEvents"]
    instants = {}
    by_frame = {}
    for event in events:
        if event.get("cat") != "cpu-steady-clock" or event.get("ph") != "X":
            continue
        frame = event["args"]["frame"]
        if event["name"] == "Present":
            if frame in instants:
                raise ValueError(f"Duplicate Present at {folder}, frame {frame}")
            instants[frame] = event["ts"] + event["dur"]
        if event["name"] in ("AcquireCommands", "Prepare.View", "ExecuteRenderGraph", "StreamPump"):
            by_frame.setdefault(frame, {})[event["name"]] = round(event["dur"] / 1000, 4)
    slow = []
    for frame in range(profile["warmup"] + 1, profile["frames"] + 1):
        delta = (instants[frame] - instants[frame - 1]) / 1000
        if delta > 1000 / 30:
            slow.append(dict(frame=frame, intervalMs=round(delta, 4), scopesMs=by_frame.get(frame, {})))
    if len(slow) != profile["submission"]["over33_33ms"]:
        raise ValueError(f"Slow frame counts disagree for {folder}")
    return dict(complete=True, overThirtyHzInterval=slow)


def sample(folder):
    p = read(folder / "profile.json")
    state = read(folder / "timing.json")
    features = state["renderFeatures"]
    if (not state["success"] or not p["hidden"] or state["droppedAdditiveRegionChanges"]
            or p["timing"] != state["overall"]["metrics"] or p["gpuPasses"] != state["overall"]["gpuPasses"]
            or p["frames"] != state["overall"]["submittedFrames"]
            or p["submission"]["intervals"] != p["frames"] - p["warmup"]):
        raise ValueError(f"Incomplete measurement at {folder}")
    if not all(features[k] for k in ("gi", "vt", "vg", "vsm")):
        raise ValueError(f"Mixed rendering paths at {folder}")
    data = features["frames"]
    # RuntimeFrameTrace stores every feature sample for the first 600 frames,
    # then one per 15 frames. The timing histograms still cover every frame.
    limit = state["mode"]["traceFrameLimit"]
    expected = [i for i in range(1, p["frames"] + 1) if i <= limit or i % 15 == 0]
    if [r["frame"] for r in data] != expected:
        raise ValueError(f"Missing sampled diagnostics in {folder}")
    if p["timing"]["presentInterval"]["samples"] != p["submission"]["intervals"]:
        raise ValueError(f"Missing native intervals in {folder}")
    if any(r["virtualResources"]["streamFailedPages"] for r in data):
        raise ValueError(f"Failed streaming in {folder}")
    direct = [r["localLights"]["directSubmitted"] for r in data]
    bounced = [r["gi"]["localLightCount"] for r in data]
    stable = [r for r in data if r["frame"] > p["warmup"]]
    rates = dict(featureSamples=len(data), steadyFeatureSamples=len(stable),
        featureStepAfterFullTrace=15 if p["frames"] > limit else 1,
        activeLights=sorted(set(direct)), mismatchedLightCounts=sum(a != b for a, b in zip(direct, bounced)),
        peakLocalMiB=round(max(r["dxgiLocalBytes"] for r in data) / 1048576, 1),
        meanDraws=round(mean(r["surfaceDrawCalls"] for r in stable), 1),
        meanSelectedVGTriangles=round(mean(r["virtualResources"]["geometrySelectedTriangles"] for r in stable)),
        meanResidentVTPages=round(mean(r["virtualResources"]["textureResidentPages"] for r in stable)),
        meanReusedVSMPages=round(mean(r["vsm"]["reusedPages"] for r in stable), 2),
        meanUpdatedVSMPages=round(mean(r["vsm"]["renderedPages"] for r in stable), 2),
        meanReusedShadowFaces=round(mean(r["localShadows"]["reusedFaces"] for r in stable), 2))
    settings = {k: v for k, v in features.items() if k not in ("frames", "lightingPresets")}
    return p, settings, rates, slow_intervals(folder, state, p)


def compare(folders):
    if len(folders) != 4:
        raise ValueError("Expected Before, After, After, Before")
    samples = [sample(f) for f in folders]
    profiles = [s[0] for s in samples]
    for field in ("adapter", "route", "frames", "warmup", "resolution"):
        if len({p[field] for p in profiles}) != 1:
            raise ValueError("Mixed " + field)
    if len({p.get("waitRegions", True) for p in profiles}) != 1:
        raise ValueError("Cannot mix normal streaming and forced waits")
    for field in ("manifest", "exe", "shaders"):
        a, b, c, d = [p[field] for p in profiles]
        if a != d or b != c:
            raise ValueError("Wrong build order for " + field)
    if any(s[1] != samples[0][1] for s in samples):
        raise ValueError("Different rendering settings or budgets")
    if any(samples[i][2]["mismatchedLightCounts"] for i in (1, 2)):
        raise ValueError("The new direct light list and GI disagree")

    def timings(section, field):
        def pair(indices):
            values = [profiles[i][section][field] for i in indices]
            return [round(mean(row[k] for row in values), 4) for k in ("p50Ms", "p95Ms")]
        return pair((0, 3)) + pair((1, 2))

    gpu = set.intersection(*(set(p["gpuPasses"]) for p in profiles))
    gpu = {name: timings("gpuPasses", name) for name in sorted(gpu)
           if all(p["gpuPasses"][name].get("samples", 1) for p in profiles)}
    cpu = {name: timings("timing", name) for name in
           ("cpuCriticalToSubmit", "commandRecording", "drawPacket", "streamPump", "graphCompile", "fenceWait")}
    if not all(math.isfinite(v) and v >= 0 for times in (gpu, cpu) for row in times.values() for v in row):
        raise ValueError("Invalid pass timing")
    return dict(route=profiles[0]["route"], adapter=profiles[0]["adapter"],
                manifests=[p["manifest"] for p in profiles], quality=samples[0][1],
                fields=["beforeP50Ms", "beforeP95Ms", "afterP50Ms", "afterP95Ms"],
                gpuPasses=gpu, cpu=cpu, resourceSamples=[s[2] for s in samples],
                waitRegions=profiles[0].get("waitRegions", True), longIntervals=[s[3] for s in samples])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", type=Path, nargs=4)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    write_json(args.output, compare(args.runs))
