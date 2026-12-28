"""Compare the staged D3D12 player on fixed town views and drive the independent playable circuit."""

import argparse
import json
import math
from pathlib import Path
import re
import statistics
import struct
import zlib

from PrepareArt import background_player, digest, environment, run, write_json
from TownLayout import route_key
from TownRoutes import VIEWPOINTS


def ppm(path, *, allow_uniform=False):
    data = path.read_bytes()
    header = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\r?\n", data)
    if not header:
        raise ValueError(f"Invalid P6 capture {path}")
    w, h = map(int, header.groups())
    pixels = data[header.end():]
    if w <= 0 or h <= 0 or len(pixels) != w * h * 3 or (not allow_uniform and max(pixels) == min(pixels)):
        raise ValueError(f"Invalid capture payload {path}")
    return w, h, pixels


def save_png(path, width, height, pixels):
    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))
    rows = b"".join(b"\0" + pixels[i:i + width * 3] for i in range(0, len(pixels), width * 3))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def scene_content(width, height, pixels):
    colors = set()
    values = []
    for y in range(0, height, 4):
        for x in range(0, width, 4):
            i = 3 * (y * width + x)
            r, g, b = pixels[i:i + 3]
            colors.add((r >> 3, g >> 3, b >> 3))
            values.append((54 * r + 183 * g + 19 * b) >> 8)
    values.sort()
    return {"quantizedColors": len(colors), "luminanceP05": values[len(values) // 20],
            "luminanceP95": values[19 * len(values) // 20]}


def contrast(first, second):
    w, h, a = ppm(first)
    w2, h2, b = ppm(second)
    if (w, h) != (w2, h2):
        raise ValueError("Different native render sizes")
    try:
        import numpy as np
    except ImportError:
        histogram = [0] * 256
        for a0, b0 in zip(a, b):
            histogram[abs(a0 - b0)] += 1
    else:
        difference = np.frombuffer(a, dtype=np.uint8).astype(np.int16) - np.frombuffer(b, dtype=np.uint8)
        histogram = np.bincount(np.abs(difference), minlength=256).tolist()
    total = len(a)
    count = 0
    for rank, frequency in enumerate(histogram):
        count += frequency
        if count >= total * .95:
            break
    return {"meanAbsolute8bit": sum(d * n for d, n in enumerate(histogram)) / total,
            "rms8bit": math.sqrt(sum(d * d * n for d, n in enumerate(histogram)) / total),
            "p95Absolute8bit": rank, "channelsDifferentOver2": sum(histogram[3:]) / total}


def runtime_result(log):
    for line in reversed(log.read_text(encoding="utf-8", errors="replace").splitlines()):
        if line.startswith("AntRuntimeResult "):
            return json.loads(line.split(" ", 1)[1])
    raise ValueError(f"Missing native runtime report in {log}")


def peak_counters(rows):
    fields = {}
    for row in rows:
        for key, value in row.items():
            if value is not None:
                fields.setdefault(key, []).append(value)
    peaks = {}
    for key, values in fields.items():
        if all(isinstance(value, dict) for value in values):
            peaks[key] = peak_counters(values)
        elif all(isinstance(value, list) for value in values):
            # Geometry LOD and texture mip counters are fixed-size arrays.
            # Preserve every bin and reject layout drift, even for an empty array.
            if not all(len(row) == len(values[0]) and all(isinstance(v, (int, float)) for v in row)
                       for row in values):
                raise ValueError(f"Incompatible frame counter array for {key}")
            peaks[key] = [max(column) for column in zip(*values, strict=True)]
        elif all(isinstance(value, (int, float)) for value in values):
            peaks[key] = max(values)
        else:
            raise ValueError(f"Incompatible frame counter values for {key}")
    return peaks


def path_for(directory, frame, last):
    return directory / ("town.ppm" if frame == last else f"town-{frame}.ppm")


def inspect_cameras(work, names, hold, stage=None, viewpoints=None):
    keys = []
    frames = {}
    subjects = {}
    if any(name.split("-")[0] in ("nora", "june", "tess") for name in names):
        if stage is None:
            raise ValueError("Resident cameras require published subject IDs")
        subjects = json.loads((stage / "Game/Tours/Subjects.json").read_text(encoding="utf-8-sig"))["Shots"]
    previous = 0
    for name in names:
        eye, target = (viewpoints or VIEWPOINTS)[name]
        start = previous + 1
        end = previous + hold
        shot = subjects.get(name, {})
        if "Schedule" in shot:
            clock = shot["Schedule"]
            phase = (end / 60 + clock["Offset"]) % clock["Period"]
            if not clock["From"] <= phase <= clock["Until"]:
                end += math.ceil((clock["From"] - phase) % clock["Period"] * 60)
        for frame in dict.fromkeys((start, end)):
            key = route_key(frame, eye, target)
            if shot:
                key.update(FovY=shot["FovY"], Subject=shot["Subject"])
            keys.append(key)
        frames[name] = end
        previous = end
    route = work / "inspection-cameras.json"
    write_json(route, {"Version": 1, "Keys": keys})
    return route, frames


def capture(label, stage, args, route, frames, extra, verify_activity=True):
    directory = args.work / label
    directory.mkdir(parents=True, exist_ok=True)
    last = max(frames.values())
    timings = directory / "timings.json"
    log = directory / "runtime.log"
    command = [stage / "AntRuntime.exe", "--rhi=d3d12", "--rhi-validation=required", "--render-hz=60", "--frame-report", "--photo-mode",
             "--resolution=" + args.resolution, f"--frames={last}", "--region-route=" + str(route), "--wait-regions",
             "--timings=" + str(timings), "--frame-capture=" + str(directory / "town.ppm"),
             "--capture-frames=" + ",".join(map(str, frames.values())), "--save=" + str(directory / "inspection.save.json"), *extra]
    if getattr(args, "capture_hidden", False):
        command.extend(("--render-hidden", "--log=" + str(directory / "engine.log")))
    command = background_player(command)
    run(command, log, directory, environment(args.work))
    evidence = {"executableSHA256": digest(command[0]), "stageManifestSHA256": digest(stage / "Manifest.json"),
              "arguments": [str(v) for v in command[1:]], "result": runtime_result(log), "shots": {}}
    if not evidence["result"].get("success", False) or evidence["result"].get("presented") != last:
        raise RuntimeError(f"{label} did not present {last} native frames")
    timings_json = json.loads(timings.read_text(encoding="utf-8-sig"))
    feature = timings_json["renderFeatures"]
    evidence["features"] = {k: v for k, v in feature.items() if k != "frames"}
    archive = stage / "Game/Tours/Subjects.json"
    subjects = json.loads(archive.read_text(encoding="utf-8-sig"))["Shots"] if archive.exists() else {}
    activities = evidence["result"].get("gameplay", {}).get("events", [])
    for name, frame in frames.items():
        path = path_for(directory, frame, last)
        w, h, pixels = ppm(path)
        save_png(directory / (name + ".png"), w, h, pixels)
        composition = scene_content(w, h, pixels)
        evidence["shots"][name] = {"frame": frame, "ppm": path.name, "sha256": digest(path),
              "meanRGB": [round(statistics.fmean(pixels[n::3]), 4) for n in range(3)], **composition}
        if name in subjects:
            subject = subjects[name]
            matching = [e for e in activities if e["name"] == "ResidentActivity" and e["step"] <= frame and
                      e.get("subject") == subject["Subject"]["Actor"]]
            clip = json.loads(matching[-1]["value"])["clip"] if matching else None
            evidence["shots"][name]["observedClip"] = clip
            if verify_activity and "Schedule" in subject and clip != subject["Schedule"]["Clip"]:
                raise RuntimeError(f"{label}/{name} observed {clip}, expected {subject['Schedule']['Clip']}")
    summary = {}
    for group in ("gi", "vsm", "virtualResources"):
        rows = [sample[group] for sample in feature["frames"]]
        summary[group] = peak_counters(rows)
    evidence["peakFrameCounters"] = summary
    write_json(directory / "capture.json", evidence)
    for name, shot in evidence["shots"].items():
        if shot["quantizedColors"] < 20 or shot["luminanceP95"] - shot["luminanceP05"] < 14:
            raise RuntimeError(f"{label}/{name} has no readable town subject; inspect its native framebuffer")
    print(label, f"{len(frames)} D3D12 captures", flush=True)
    return evidence


def visual(args):
    route, frames = inspect_cameras(args.work, args.views, args.hold, args.stage)
    cases = {
        "on": (args.stage, []), "evening": (args.stage, ["--lighting-preset=blue-hour"]),
        "no-gi": (args.stage, ["--gi=off"]), "no-vt": (args.stage, ["--vt=off"]),
        "no-vsm": (args.stage, ["--vsm=off"]), "no-vg": (args.stage, ["--vg=off"]),
        "reference": (args.reference, ["--vt=off", "--vg=off"]),
    }
    if "pressure" in args.cases:
        budget = args.work / "pressure.json"
        write_json(budget, {"Version": 1, "ShadowPages": 4, "TexturePages": 6, "GeometryPages": 12,
                           "UploadBytesPerFrame": 262144, "GeometryPixelError": .75})
        cases["pressure"] = (args.stage, ["--render-overrides=" + str(budget)])
    results = {}
    for label in args.cases:
        stage, extra = cases[label]
        if stage is None:
            raise ValueError("reference comparison needs --reference")
        results[label] = capture(label, stage, args, route, frames, extra)
    base = args.work / "on" / "capture.json"
    if base.is_file():
        on = json.loads(base.read_text(encoding="utf-8"))
        candidates = {name: record for name, record in results.items() if name != "on"}
        comparisons = {name: {view: contrast(args.work / "on" / on["shots"][view]["ppm"], args.work / name / record["shots"][view]["ppm"])
                           for view in args.views} for name, record in candidates.items()}
        write_json(args.work / "image-differences.json", comparisons)
        signals = {"no-gi": ("gi", "gi", "primaryRays"), "no-vsm": ("vsm", "vsm", "renderedPages"),
                 "no-vt": ("vt", "virtualResources", "textureFeedbackPages"),
                 "no-vg": ("vg", "virtualResources", "geometrySelectedTriangles")}
        for label, (flag, group, counter) in signals.items():
            if label not in candidates:
                continue
            disabled = candidates[label]
            if disabled["features"][flag] or disabled["peakFrameCounters"][group].get(counter, 0) != 0:
                raise RuntimeError(f"{label} still reports work for {flag}")
            if not any(result["rms8bit"] > .08 and result["channelsDifferentOver2"] > .0002
                       for result in comparisons[label].values()):
                raise RuntimeError(f"{label} has no measurable pixel contribution on this route")
        if "on" in results:
            counters = on["peakFrameCounters"]
            required = (("gi", "primaryRays"), ("vsm", "renderedPages"), ("vsm", "reusedPages"),
                      ("virtualResources", "textureFeedbackPages"), ("virtualResources", "geometrySelectedClusters"))
            missing = [f"{g}.{k}" for g, k in required if counters[g].get(k, 0) <= 0]
            if missing:
                raise RuntimeError(f"Town run lacks active feature work: {missing}")


def travel(args):
    label = args.mode if args.backend == "d3d12" else args.mode + "-null"
    directory = args.work / label
    directory.mkdir(parents=True, exist_ok=True)
    tours = args.stage / "Game/Tours"
    command = [args.stage / "AntRuntime.exe", "--rhi=" + args.backend, "--render-hz=60",
             "--resolution=" + args.resolution, "--timings=" + str(directory / "timings.json"),
             "--save=" + str(directory / "player.save.json")]
    if args.backend == "d3d12" and (args.mode == "walk" or args.validation):
        command.append("--rhi-validation=required")
    elif args.backend == "null":
        command.extend(("--gi=off", "--vt=off", "--vsm=off", "--vg=off"))
    if args.mode == "performance":
        route = args.route or tours / "MainCamera.json"
        limit = json.loads(route.read_text(encoding="utf-8-sig"))["Keys"][-1]["Frame"]
        command.extend(("--region-route=" + str(route), "--frames=" + str(limit)))
    else:
        route = args.route or tours / "MainWalk.json"
        command.extend(("--walk-route=" + str(route), "--walk-report=" + str(directory / "walk.json")))
    if args.wait_regions:
        command.append("--wait-regions")
    if args.pace:
        command.append("--pace-render")
    log = directory / "runtime.log"
    command = background_player(command)
    run(command, log, directory, environment(args.work))
    evidence = {"result": runtime_result(log), "executable": digest(command[0]),
              "stage": digest(args.stage / "Manifest.json"), "arguments": [str(o) for o in command[1:]]}
    if args.mode == "walk":
        walked = json.loads((directory / "walk.json").read_text(encoding="utf-8-sig"))
        if not walked["complete"] or walked["completed"] != walked["total"]:
            raise RuntimeError("Player did not finish every waypoint")
        save = directory / "player.save.json"
        saved = json.loads(save.read_text(encoding="utf-8-sig"))
        restore_route = directory / "restore-route.json"
        write_json(restore_route, {"Version": 1, "Waypoints": [{"Name": "Read the lookout checkpoint", "Feet": saved["position"],
                   "Checkpoint": "restore", "Radius": .16, "HeightTolerance": .18, "TimeoutSeconds": 6}]})
        restored = [command[0], "--rhi=" + args.backend, "--render-hz=60", "--resolution=" + args.resolution,
                  "--resume", "--save=" + str(save), "--wait-regions", "--walk-route=" + str(restore_route),
                  "--walk-report=" + str(directory / "restored-walk.json")]
        if args.backend == "d3d12":
            restored.append("--rhi-validation=required")
        else:
            restored.extend(("--gi=off", "--vt=off", "--vsm=off", "--vg=off"))
        evidence["savedSHA256"] = digest(save)
        run(restored, directory / "restored.log", directory, environment(args.work))
        report = json.loads((directory / "restored-walk.json").read_text(encoding="utf-8-sig"))
        if not report["complete"] or not report["waypoints"][0]["checkpointRestored"]:
            raise RuntimeError("New player process did not restore the lookout checkpoint")
        evidence["restoredFeet"] = report["waypoints"][0]["feet"]
    write_json(directory / "receipt.json", evidence)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--mode", choices=("visual", "walk", "performance"), default="visual")
    parser.add_argument("--backend", choices=("d3d12", "null"), default="d3d12", help="Backend for the travel modes")
    parser.add_argument("--route", type=lambda p: Path(p).resolve(), help="Author's walk/camera route override before recooking")
    parser.add_argument("--resolution", default="960x600")
    parser.add_argument("--views", nargs="+", choices=VIEWPOINTS, default=list(VIEWPOINTS))
    parser.add_argument("--hold", type=int, default=48)
    parser.add_argument("--capture-hidden", action="store_true",
                        help="Render the fixed camera captures in a full-size hidden window and keep a session log")
    parser.add_argument("--cases", nargs="+", default=["on", "evening", "no-gi", "no-vt", "no-vsm", "no-vg", "reference", "pressure"])
    parser.add_argument("--wait-regions", action="store_true")
    parser.add_argument("--pace", action="store_true")
    parser.add_argument("--validation", action="store_true", help="Enable the D3D12 validation layer during performance measurements")
    args = parser.parse_args()
    if args.hold < 1 or len(args.views) != len(set(args.views)):
        parser.error("Camera views must be unique and the hold must contain at least one frame")
    args.work = args.work.resolve()
    args.work.mkdir(parents=True, exist_ok=True)
    args.stage = args.stage.resolve()
    if args.reference:
        args.reference = args.reference.resolve()
    if args.mode == "visual":
        visual(args)
    else:
        travel(args)
