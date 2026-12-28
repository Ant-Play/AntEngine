"""Compare a fixed camera with a 36 mm truck move under the same animation and light clock."""
import argparse
import json
from pathlib import Path
import sys

import numpy as np

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from PrepareArt import digest, environment, run, write_json
from TownLayout import route_key
from VerifyTown import path_for, ppm, runtime_result
from VerifyTemporal import measure

REGIONS = {
    "garden": {
        "nearNeedles": (58, 240, 544, 794),
        "alder": (715, 100, 986, 441),
        "wallControl": (1658, 263, 1809, 412),
    },
    "arrival": {
        "canopy": (761, 70, 1102, 375),
        "sidewalk": (514, 693, 818, 728),
        "shade": (680, 871, 1191, 994),
    },
}


def brightness(work, frames, boxes, last):
    # Average *before* differencing to separate coherent brightness shifts
    # from the much larger pixel changes at moving silhouette edges.
    history = {k: [] for k in boxes}
    for frame in frames:
        w, h, pixels = ppm(path_for(work, frame, last))
        image = np.frombuffer(pixels, np.uint8).reshape(h, w, 3)
        for name, (x, y, right, bottom) in boxes.items():
            rows, cols = (bottom - y) // 16, (right - x) // 16
            crop = image[y:y + rows * 16, x:x + cols * 16]
            blocks = crop.reshape(rows, 16, cols, 16, 3).mean(axis=(1, 3))
            history[name].append(blocks @ np.array([.2126, .7152, .0722]))
    result = {}
    for name, series in history.items():
        delta = np.diff(np.stack(series), axis=0)
        result[name] = {
            "peakMeanShift8bit": float(np.max(np.abs(delta.mean(axis=(1, 2))))),
            "blockMeanAbs8bit": float(np.mean(np.abs(delta))),
            "blockP99Abs8bit": float(np.percentile(np.abs(delta), 99)),
        }
    return result


def verify(stage, work, remeasure=False):
    stage = stage.resolve(strict=True)
    work = work.resolve()
    work.mkdir(parents=True, exist_ok=remeasure)
    route = work / "route.json"
    views = json.loads((SAMPLE / "SourceArt/StreetStudy/Cameras.json").read_bytes())["views"]
    keys, frames, ranges = [], [], {}
    for index, name in enumerate(REGIONS):
        eye, target = views[name]["eye"], views[name]["target"]
        start = 210 * index
        for tick, offset in [(1, 0), (186, 0), (210, .036)]:
            def shifted(point):
                return (point[0] + offset, *point[1:])
            keys.append(dict(route_key(start + tick, shifted(eye), shifted(target)), FovY=views[name]["fovy"]))
        ranges[name] = dict(hold=range(start + 171, start + 187), move=range(start + 186, start + 211))
        frames.extend(range(start + 171, start + 211))
    if remeasure:
        record = json.loads((work / "measurements.json").read_bytes())
        if record["manifest"] != digest(stage / "Manifest.json") or record["route"] != digest(route):
            raise ValueError("readbacks belong to a different package or route")
    else:
        write_json(route, {"Version": 1, "Keys": keys})
        write_json(work / "settings.json", {"version": 1, "volume": 0})
    cmd = [stage / "AntRuntime.exe", "--rhi=d3d12", "--render-hidden", "--wait-regions", "--photo-mode",
           "--render-hz=60", "--pace-render", "--resolution=1920x1080", "--region-route=" + str(route),
           "--lighting-preset=afternoon", "--frames=" + str(frames[-1]), "--frame-capture=" + str(work / "town.ppm"),
           "--capture-frames=" + ",".join(map(str, frames)), "--save=" + str(work / "slot.json"),
           "--log=" + str(work / "engine.log")]
    log = work / "console.log"
    if not remeasure:
        run(cmd, log, work, environment(work))
    result = runtime_result(log)
    if not result["success"] or result["presented"] != frames[-1]:
        raise ValueError(f"incomplete render at {work}")
    data = {"manifest": digest(stage / "Manifest.json"), "route": digest(route), "frames": len(frames),
            "regions": REGIONS, "views": {}}
    for name, segments in ranges.items():
        data["views"][name] = {key: measure(work, subframes, REGIONS[name], frames[-1])
                               for key, subframes in segments.items()}
        for key, subframes in segments.items():
            values = brightness(work, subframes, REGIONS[name], frames[-1])
            for region, sample in values.items():
                data["views"][name][key][region].update(sample)
    write_json(work / "measurements.json", data)
    print("Measured", len(frames), "native readbacks", flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage", required=True, type=Path)
    p.add_argument("--work", required=True, type=Path)
    p.add_argument("--remeasure", action="store_true", help="Measure existing PPM frames after verifying the package and route")
    verify(**vars(p.parse_args()))
