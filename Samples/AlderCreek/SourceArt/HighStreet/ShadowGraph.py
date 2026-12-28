"""Inspect the D3D12 virtual-shadow transition sequence saved by AntDynamicLightingProof."""
import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, write_json


def verify(directory, output):
    records = {}
    for label in ("1", "1-secondary", "2", "3", "4", "5", "6"):
        prefix = "vsm-temporal-frame-" + label
        path = directory / (prefix + "-graph.json")
        doc = json.loads(path.read_bytes())
        table, = [r for r in doc["resources"] if r["name"] == "VirtualShadow.PageTable"]
        if table["kind"] != "buffer" or table["uploadFence"] or table["transient"]:
            raise ValueError(f"Unexpected standalone upload or transient table on {label}")
        jobs = [p for p in doc["passes"] if p["name"] == "VirtualShadow.UploadPageTable"]
        sampling, = [p for p in doc["passes"] if p["name"] == "SceneBasePass"]
        readers = [u for u in sampling["uses"] if u["resource"] == table["id"] and u["read"]]
        if not readers or table["finalAccess"] != "ShaderResource":
            raise ValueError(f"No shader read on {label}")
        size = 0
        if label in ("1-secondary", "6"):
            if jobs:
                raise ValueError(f"Identical table should not be uploaded on {label}")
        else:
            upload, = jobs
            use, = upload["uses"]
            size = use["rangeEnd"]
            if (not use["write"] or use["read"] or use["access"] != "CopyDest"
                    or table["id"] != use["resource"] or use["rangeBegin"] != 0
                    or size <= 0 or size > 4096 or upload["id"] not in sampling["dependsOn"]):
                raise ValueError(f"Missing upload dependency or invalid table size on {label}")
        records[label] = dict(bytes=size, trace=digest(path), image=digest(directory / (prefix + ".ppm")))
    if records["1"]["image"] != records["1-secondary"]["image"] or records["5"]["image"] != records["6"]["image"]:
        raise ValueError("A stationary secondary view changed the shadow image")
    if records["1"]["image"] == records["5"]["image"]:
        raise ValueError("No visible change across the shadow transition")
    write_json(output, records)
    print("Verified page table bytes", [v["bytes"] for v in records.values()])


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--graphs", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    args = p.parse_args()
    verify(args.graphs.resolve(strict=True), args.output.resolve())
