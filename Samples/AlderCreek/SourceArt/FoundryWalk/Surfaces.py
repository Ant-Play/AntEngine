"""Compare Blender exports in the project's published GLB archives.

The audit compares local, mesh-space positions with multiplicity. Reordering
faces, reversing winding and renaming a mesh do not hide changes in the set of
collapsed triangles. It is not a manifold or self-intersection test.
"""
import argparse
from collections import Counter
import gzip
import hashlib
import json
from pathlib import Path
import struct
import sys

import numpy as np

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from PrepareArt import digest, write_json


def load(folder, record):
    path = (folder / record["archive"]).resolve(strict=True)
    if not path.is_relative_to(folder) or digest(path) != record["archiveSHA256"]:
        raise ValueError(f"Unexpected archive {path}")
    with gzip.open(path, "rb") as f:
        data = f.read(record["glbBytes"] + 1)
    if len(data) != record["glbBytes"] or hashlib.sha256(data).hexdigest() != record["glbSHA256"]:
        raise ValueError(f"GLB does not match manifest at {path}")
    return data


def inspect(raw):
    magic, version, total, size, kind = struct.unpack_from("<4sIII4s", raw)
    if magic != b"glTF" or version != 2 or total != len(raw) or kind != b"JSON":
        raise ValueError("Expected the project's GLB 2.0 format")
    document = json.loads(raw[20:20 + size])
    length, kind = struct.unpack_from("<I4s", raw, 20 + size)
    start = 28 + size
    if kind != b"BIN\0" or start + length != total:
        raise ValueError("Expected one embedded buffer")

    def view(index):
        a = document["accessors"][index]
        b = document["bufferViews"][a["bufferView"]]
        if b.get("buffer", 0) != 0 or "sparse" in a:
            raise ValueError("Only dense, embedded attributes are supported")
        dtype = np.dtype({5121: "u1", 5123: "<u2", 5125: "<u4", 5126: "<f4"}[a["componentType"]])
        size = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        offset, local = b.get("byteOffset", 0), a.get("byteOffset", 0)
        count, width = a["count"], size * dtype.itemsize
        stride = b.get("byteStride", width)
        if (min(offset, local) < 0 or count <= 0 or stride < width or offset + b["byteLength"] > length
                or local + (count - 1) * stride + width > b["byteLength"]):
            raise ValueError(f"Out-of-bounds attribute {index}")
        return np.ndarray((count, size), dtype, raw, start + offset + local, strides=(stride, dtype.itemsize))

    count, low, high = 0, float("inf"), 0.0
    collapsed = []
    affected = Counter()
    for mesh in document["meshes"]:
        for part in mesh["primitives"]:
            a = part["attributes"]
            if part.get("mode", 4) != 4 or "material" not in part:
                raise ValueError("Expected material-bound triangles")
            pos, normals, uv = (view(a[key]) for key in ("POSITION", "NORMAL", "TEXCOORD_0"))
            if (pos.shape[1] != 3 or normals.shape != pos.shape or uv.shape != (len(pos), 2)
                    or not all(np.isfinite(array).all() for array in (pos, normals, uv))):
                raise ValueError(f"Invalid vertex data in {mesh.get('name')}")
            norm = np.linalg.norm(normals, axis=1)
            low, high = min(low, float(norm.min())), max(high, float(norm.max()))
            indices = view(part["indices"]).reshape(-1, 3)
            if indices.dtype.kind != "u" or indices.max() >= len(pos):
                raise ValueError("Invalid triangle indices")
            xyz = pos[indices].astype(np.float64)
            area = np.cross(xyz[:, 1] - xyz[:, 0], xyz[:, 2] - xyz[:, 0])
            for points in xyz[(area == 0).all(axis=1)]:
                key = np.asarray(sorted(map(tuple, points)), dtype="<f4").tobytes()
                collapsed.append(hashlib.sha256(key).hexdigest())
                affected[mesh.get("name", "unnamed")] += 1
            count += len(indices)
    if not count or low < .999 or high > 1.001:
        raise ValueError("Missing triangles or invalid normal length")
    return dict(triangles=count, zeroArea=len(collapsed), normalBounds=[low, high], affected=dict(affected),
                signature=hashlib.sha256("".join(sorted(collapsed)).encode()).hexdigest())


def compare(before, after, output):
    old, new = [json.loads(path.read_bytes())["Assets"] for path in (before, after)]
    if old.keys() != new.keys():
        raise ValueError("Expected the same source groups")
    results = {}
    for name, record in new.items():
        if old[name]["glbSHA256"] == record["glbSHA256"]:
            continue
        # The published directory retains the earlier content-addressed archives.
        left = inspect(load(after.parent, old[name]))
        right = inspect(load(after.parent, record))
        same = left["signature"] == right["signature"]
        results[name] = dict(before=left, after=right, zeroAreaCoordinatesIdentical=same)
        print(name, left["triangles"], right["triangles"], "unchanged collapsed triangles", same, flush=True)
    write_json(output, results)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, required=True, help="Previous published manifest")
    parser.add_argument("--after", type=Path, default=SAMPLE / "SourceArt/Published/manifest.json")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    compare(args.before.resolve(strict=True), args.after.resolve(strict=True), args.output.resolve())
