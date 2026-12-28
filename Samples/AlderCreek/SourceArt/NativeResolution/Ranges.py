"""Compare the normal and uncropped mesh packets using the same 4K player and route."""
import argparse
import json
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, write_json
from SourceArt.NativeResolution.Capture import capture
from SourceArt.NativeResolution.Compare import compare


def verify(stage, work, reference):
    def read(path):
        return json.loads(path.read_bytes())

    flag = "ANT_RENDER_WHOLE_MESHES"
    if os.environ.get(flag):
        raise ValueError("Start from normal render settings")
    manifest = digest(stage/"Manifest.json")
    if reference is None:
        reference = work/"trimmed"
        capture(stage, reference, 2160)
    whole = work/"whole"
    os.environ[flag] = "1"
    try:
        capture(stage, whole, 2160)
    finally:
        os.environ.pop(flag, None)
    for folder in (reference, whole):
        receipt = read(folder/"receipt.json")
        if (receipt["manifest"] != manifest or receipt["exe"] != digest(stage/"AntRuntime.exe")
                or receipt["resolution"] != [3840, 2160]):
            raise ValueError(f"Different renderer at {folder}")
    def samples(folder):
        return [f["rasterRanges"] for f in read(folder/"timing.json")["renderFeatures"]["frames"]]
    a = samples(whole)
    b = samples(reference)
    if (len(a) != len(b) or any(any(r.values()) for r in a)
            or max(r["buildTriangles"] for r in b) > 32768
            or not all(sum(r[k] for r in b) > 0 for k in ("cameraRejectedTriangles", "shadowRejectedTriangles"))):
        raise ValueError("Expected bounded preparation, and both types of draw trimming")
    proof = compare(whole, reference)
    proof["featureSamples"] = len(b)
    proof["summedCounters"] = {key: sum(row[key] for row in b) for key in b[0]}
    write_json(work/"proof.json", proof)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--reference", type=Path, help="Optional default 4K Capture.py afternoon directory")
    args = parser.parse_args()
    verify(args.stage.resolve(strict=True), args.work.resolve(), args.reference)
