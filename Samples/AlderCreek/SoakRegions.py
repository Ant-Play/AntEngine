"""Exercise repeated additive load, cancellation and unload in one staged player and sample its process."""

import argparse
import ctypes
from ctypes import wintypes
import json
from pathlib import Path
import statistics
import subprocess
import time

from PrepareArt import background_player, hidden_process, digest, environment, write_json
from TownLayout import route_key
from VerifyTown import runtime_result


class ProcessMemory(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("faults", wintypes.DWORD)] + [
        (key, ctypes.c_size_t) for key in ("peakWorking", "working", "peakPaged", "paged", "peakNonPaged", "nonPaged",
                                         "pagefile", "peakPagefile", "private")]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--cycles", type=int, default=48)
    parser.add_argument("--dwell", type=float, default=6, help="Seconds at each end of a loading round trip")
    parser.add_argument("--hz", type=int, default=20)
    parser.add_argument("--backend", choices=("null", "d3d12"), default="null")
    parser.add_argument("--resolution", default="1920x1080")
    args = parser.parse_args()
    if args.cycles < 4 or args.dwell < 2 or not 1 <= args.hz <= 120:
        raise ValueError("invalid soak dimensions")
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    stage = args.stage.resolve()
    square = ((3, -10, 1.63), (0, -12.5, 3.3))
    roof = ((40, 45.2, 7.07), (2, -7, 4.6))
    keys = []
    frame = 1
    for _ in range(args.cycles):
        # A fast reversal starts a request, then returns to the previous neighborhood.
        # Both long dwells allow a fresh set of real region owners to be published and retired.
        for position, length in ((square, args.dwell), (roof, .15), (square, .35), (roof, args.dwell)):
            count = max(2, round(length * args.hz))
            keys.extend((route_key(frame, *position), route_key(frame + count - 1, *position)))
            frame += count
    route = work / "region-soak.json"
    write_json(route, {"Version": 1, "Keys": keys})
    graphics = ["--resolution=" + args.resolution] if args.backend == "d3d12" else ["--gi=off", "--vt=off", "--vsm=off", "--vg=off"]
    args_native = [stage / "AntRuntime.exe", "--rhi=" + args.backend, *graphics,
                 "--render-hz=" + str(args.hz), "--pace-render", "--region-route=" + str(route), "--frames=" + str(frame - 1),
                 "--timings=" + str(work / "timings.json"), "--save=" + str(work / "player.save.json")]
    api = ctypes.WinDLL("kernel32", use_last_error=True)
    ps = ctypes.WinDLL("psapi", use_last_error=True)
    ps.GetProcessMemoryInfo.argtypes = (wintypes.HANDLE, ctypes.POINTER(ProcessMemory), wintypes.DWORD)
    api.GetProcessHandleCount.argtypes = (wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD))
    samples = []
    start = time.monotonic()
    log = work / "runtime.log"
    with log.open("wb") as stream, (work / "samples.jsonl").open("w", encoding="utf8") as sampled:
        process = subprocess.Popen(background_player(args_native), cwd=stage, env=environment(work), **hidden_process(),
                                 stdout=stream, stderr=subprocess.STDOUT)
        while process.poll() is None:
            memory = ProcessMemory()
            memory.cb = ctypes.sizeof(memory)
            handles = wintypes.DWORD()
            if ps.GetProcessMemoryInfo(int(process._handle), ctypes.byref(memory), memory.cb) and api.GetProcessHandleCount(int(process._handle), ctypes.byref(handles)):
                row = {"seconds": round(time.monotonic() - start, 3), "privateBytes": memory.private,
                     "workingBytes": memory.working, "handles": handles.value}
                samples.append(row)
                sampled.write(json.dumps(row) + "\n")
                sampled.flush()
            try:
                process.wait(timeout=2)
            except subprocess.TimeoutExpired:
                continue
    if process.returncode:
        raise RuntimeError(f"Player exited {process.returncode}; inspect {log}")
    result = runtime_result(log)
    region = result["additiveRegions"]
    timing = json.loads((work / "timings.json").read_text(encoding="utf-8-sig"))
    duration = time.monotonic() - start

    def window(begin, end):
        selected = [s for s in samples if begin <= s["seconds"] <= end]
        return {k: {"median": statistics.median(s[k] for s in selected), "min": min(s[k] for s in selected),
                   "max": max(s[k] for s in selected)} for k in ("privateBytes", "workingBytes", "handles")}
    record = {"mode": "paced async streaming with " + args.backend, "cycles": args.cycles, "wallSeconds": duration,
            "frames": result["presented"], "stageManifest": digest(stage / "Manifest.json"), "executable": digest(args_native[0]),
            "regions": region, "streaming": result["streaming"], "liveManagedComponents": result["gameplay"]["liveManagedComponents"],
            "firstWarmQuarter": window(duration * .20, duration * .45), "lastQuarter": window(duration * .75, duration),
            "peakPrivateBytes": max(s["privateBytes"] for s in samples), "peakHandles": max(s["handles"] for s in samples),
            "recordedRegionChanges": len(timing["additiveRegionChanges"]), "droppedStreamEvents": timing["droppedAssetStreamEvents"]}
    health = timing["streamingHealth"]
    manifest = json.loads((stage / "Manifest.json").read_text(encoding="utf-8-sig"))
    by_path = {a["LogicalPath"]: a["Id"] for a in manifest["Assets"]}
    config = json.loads((stage / "Game/regions.json").read_text(encoding="utf-8-sig"))
    expected = {by_path[r["Scene"]] for r in config["Regions"]}
    observed_ids = {gid for event in timing["additiveRegionChanges"] for gid in event["active"]}
    phases = {}
    for event in health["samples"]:
        jobs = event["stream"]
        if (event["wallMs"] / 1000 < 2 * args.dwell or event["pendingRegions"] or event["pendingScene"] or
            jobs["queuedJobs"] or jobs["inFlightJobs"] or event["phase"] != "presented"):
            continue
        key = "/".join(sorted(event["activeRegions"]))
        host = min(samples, key=lambda s: abs(s["seconds"] - event["wallMs"] / 1000))
        phases.setdefault(key, []).append({**host, "readyJobs": jobs["readyJobs"], "leasedJobs": jobs["leasedJobs"],
           "activeTickets": jobs["activeTickets"], "managed": event["liveManagedComponents"]})
    comparable = {}
    for key, observed in phases.items():
        if len(observed) < 4:
            continue
        tail = max(2, len(observed) // 5)
        fields = ("privateBytes", "handles", "readyJobs", "leasedJobs", "activeTickets", "managed")
        comparable[key] = {"samples": len(observed), "first": {f: statistics.median(r[f] for r in observed[:tail]) for f in fields},
                          "last": {f: statistics.median(r[f] for r in observed[-tail:]) for f in fields},
                          "range": {f: [min(r[f] for r in observed), max(r[f] for r in observed)] for f in fields}}
    record.update(settledPhases=comparable, droppedHealthSamples=health["droppedSamples"],
                  observedRegionIDs=sorted(observed_ids), missingRegions=sorted(expected - observed_ids))
    if args.backend == "d3d12":
        features = timing["renderFeatures"]
        if not all(features[name] for name in ("gi", "vt", "vsm", "vg")):
            raise RuntimeError("The staging project did not enable all four rendering features")
        frames_per_cycle = (frame - 1) // args.cycles
        cycles = [[] for _ in range(args.cycles)]
        for sample in features["frames"]:
            cycles[(sample["frame"] - 1) // frames_per_cycle].append(sample)
        gpu_cycles = []
        for number, cycle in enumerate(cycles, 1):
            if not cycle:
                raise RuntimeError(f"No renderer samples in round trip {number}")
            gpu_cycles.append({
                "roundTrip": number, "samples": len(cycle),
                "peakDxgiLocalBytes": max(s["dxgiLocalBytes"] for s in cycle),
                "peakStaticArenaBytes": max(s["gi"]["staticArenaBytes"] for s in cycle),
                "peakPendingStaticChunks": max(s["gi"]["staticChunksPending"] for s in cycle),
                "peakTexturePages": max(s["virtualResources"]["textureResidentPages"] for s in cycle),
                "peakTextureMissing": max(s["virtualResources"]["textureMissingPages"] for s in cycle),
                "peakTextureUploadBytes": max(s["virtualResources"]["textureUploadedBytes"] for s in cycle),
                "peakGeometryPages": max(s["virtualResources"]["geometryResidentPages"] for s in cycle),
                "peakGeometryFallbackClusters": max(s["virtualResources"]["geometryFallbackClusters"] for s in cycle),
                "peakGeometrySelectedTriangles": max(s["virtualResources"]["geometrySelectedTriangles"] for s in cycle),
                "peakGeometryUploadBytes": max(s["virtualResources"]["geometryUploadedBytes"] for s in cycle),
                "peakShadowPages": max(s["vsm"]["residentPages"] for s in cycle),
            })
        record["gpu"] = {"adapter": timing["adapter"], "driver": timing["driver"], "roundTrips": gpu_cycles,
                         "dxgi": timing["overall"]["dxgiMemory"], "metrics": timing["overall"]["metrics"],
                         "maxStreamFailures": max(s["virtualResources"]["streamFailedPages"] for s in features["frames"])}
    write_json(work / "soak.json", record)
    print(json.dumps(record, ensure_ascii=False))
    if (not result["success"] or region["failures"] or region["activations"] < 2 * args.cycles or
        region["unloads"] < args.cycles or len(comparable) < 2 or expected - observed_ids):
        raise RuntimeError("Inspect soak.json: not enough successful, settled round trips")
    for key, pair in comparable.items():
        for name in ("readyJobs", "leasedJobs", "activeTickets", "managed"):
            if pair["first"][name] != pair["last"][name]:
                raise RuntimeError(f"{name} did not return to its settled ownership count in {key}")
    if args.backend == "d3d12":
        if record["gpu"]["maxStreamFailures"] or any(
            min(c[k] for k in ("peakDxgiLocalBytes", "peakStaticArenaBytes", "peakTexturePages", "peakGeometryPages", "peakShadowPages")) <= 0
            for c in gpu_cycles):
            raise RuntimeError("A round trip lacked residency evidence or reported a virtual page stream failure")
        if any(c["peakGeometryPages"] > features["geometryPageBudget"] or c["peakTexturePages"] > 2 * features["texturePageBudget"] or
               c["peakShadowPages"] > features["shadowPageBudget"] for c in gpu_cycles):
            raise RuntimeError("A physical page pool exceeded its configured capacity")
        if not all(max(c[k] for c in gpu_cycles) > 0 for k in ("peakGeometryUploadBytes", "peakTextureUploadBytes")):
            raise RuntimeError("The round trips did not record both texture and geometry transfers")


if __name__ == "__main__":
    main()
