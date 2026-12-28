"""Measure both frame-to-frame variation and retained contrast in the same capture regions."""
import argparse
import json
from pathlib import Path
import sys
import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from VerifyTown import path_for, ppm
from PrepareArt import digest, write_json


def read(p):
    return json.loads(p.read_bytes())


def luminance(folder, frame, last, resolution):
    w, h, data = ppm(path_for(folder, frame, last))
    if (w, h) != tuple(resolution):
        raise ValueError("Unexpected capture dimensions")
    rgb = np.frombuffer(data, dtype=np.uint8).reshape((h, w, 3)).astype(np.float32)
    return rgb[:, :, 0] * .2126 + rgb[:, :, 1] * .7152 + rgb[:, :, 2] * .0722


def gradient(image):
    # Centred finite differences on the display image, with the edge excluded.
    x = (image[..., 1:-1, 2:] - image[..., 1:-1, :-2]) * .5
    y = (image[..., 2:, 1:-1] - image[..., :-2, 1:-1]) * .5
    return float(np.sqrt(np.mean(x * x + y * y, dtype=np.float64)))


def inspect(folder, doc):
    if digest(folder / "camera.json") != doc["camera"] or doc["submitted"] != 429:
        raise ValueError(f"Unexpected camera sequence at {folder}")
    results = {}
    for i, (view, boxes) in enumerate(doc["boxes"].items()):
        patches = {name: [] for name in boxes}
        for local in range(111, 138):
            image = luminance(folder, i * 143 + local, doc["submitted"], doc.get("resolution", [1920, 1080]))
            for name, (x, y, end_x, end_y) in boxes.items():
                patches[name].append(image[y:end_y, x:end_x].copy())
        for name, frames in patches.items():
            stationary = np.stack(frames[:11])
            moving = np.stack(frames[10:27])
            mean = stationary.mean(axis=0)
            variation = np.abs(np.diff(stationary, axis=0))
            reference = doc["measurements"][view]
            results[name] = dict(view=view,
                heldMeanRGB=reference["hold"][name]["meanAbs8bit"],
                dollyMeanRGB=reference["dolly"][name]["meanAbs8bit"],
                holdEdgeRms=gradient(mean), dollyEdgeRms=gradient(moving),
                heldP999Luma=float(np.quantile(variation, .999)),
                heldOver8Luma=float((variation > 8.).mean()))
    return results


def compare(left, right, output):
    a, b = [read(p / "continuity.json") for p in (left, right)]
    size = a.get("resolution", [1920, 1080])
    if a["boxes"] != b["boxes"] or a["camera"] != b["camera"] or size != b.get("resolution", [1920, 1080]):
        raise ValueError("Regions and routes must match")
    before = inspect(left, a)
    after = inspect(right, b)
    rows = {}
    for name, old in before.items():
        new = after[name]
        rows[name] = dict(before=old, after=new,
                          heldEdgeRatio=new["holdEdgeRms"] / old["holdEdgeRms"],
                          dollyEdgeRatio=new["dollyEdgeRms"] / old["dollyEdgeRms"])
        print(name, "hold delta", round(old["heldMeanRGB"], 4), round(new["heldMeanRGB"], 4),
              "hold/moving gradients", round(rows[name]["heldEdgeRatio"], 4),
              round(rows[name]["dollyEdgeRatio"], 4))
    write_json(output, dict(before=a["package"], after=b["package"], camera=a["camera"],
                            resolution=size, holdFrames=11, movingFrames=17, travelMm=64, regions=rows))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("before", "after", "output"):
        parser.add_argument("--" + arg, type=Path, required=True)
    opts = parser.parse_args()
    compare(opts.before, opts.after, opts.output)
