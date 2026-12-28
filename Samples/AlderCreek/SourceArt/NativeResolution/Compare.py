"""Compare the original, unscaled 8-bit display buffers from a matched camera sequence."""
import argparse
import json
from pathlib import Path
import sys
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, write_json
from VerifyTown import path_for, ppm


def read(p):
    return json.loads(p.read_bytes())


def edge_rms(pixels):
    y = pixels[:, :, 0].astype(np.float32) * .2126 + pixels[:, :, 1] * .7152 + pixels[:, :, 2] * .0722
    dx = y[1:-1, 2:] - y[1:-1, :-2]
    dy = y[2:, 1:-1] - y[:-2, 1:-1]
    return float(.5 * np.sqrt(np.mean(dx*dx + dy*dy, dtype=np.float64)))


def compare(a, b):
    records = [read(folder / "receipt.json") for folder in (a, b)]
    for key in ("resolution", "route", "preset", "submitted"):
        if records[0][key] != records[1][key]:
            raise ValueError("Mismatched " + key)
    if list(records[0]["shots"]) != list(records[1]["shots"]):
        raise ValueError("Unmatched photos")
    report = dict(before=records[0]["manifest"], after=records[1]["manifest"],
                  route=records[0]["route"], resolution=records[0]["resolution"], photos={})
    for name, shot in records[0]["shots"].items():
        images = []
        for folder, rec in zip((a, b), records):
            spec = rec["shots"][name]
            path = path_for(folder, spec["frame"], rec["submitted"])
            if (spec["frame"] != shot["frame"] or digest(path) != spec["readback"]
                    or digest(folder / (name + ".png")) != spec["image"]):
                raise ValueError(f"Unverified image {folder}/{name}")
            w, h, data = ppm(path)
            if [w, h] != rec["resolution"]:
                raise ValueError("Wrong frame dimensions")
            images.append(np.frombuffer(data, np.uint8).reshape(h, w, 3))
        left, right = images
        delta = np.abs(left.astype(np.int16) - right)
        peak = delta.max(axis=2)
        row = dict(meanAbs8bit=float(delta.mean()), over8=float((peak > 8).mean()),
                   maxChannelDelta=int(peak.max()), edgeRatio=edge_rms(right) / edge_rms(left),
                   brightnessRatio=float(right.mean() / left.mean()))
        report["photos"][name] = row
        print(name, *(round(v, 5) for v in row.values()), flush=True)
    return report


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("before", "after", "output"):
        p.add_argument("--" + key, type=Path, required=True)
    args = p.parse_args()
    write_json(args.output, compare(args.before.resolve(strict=True), args.after.resolve(strict=True)))
