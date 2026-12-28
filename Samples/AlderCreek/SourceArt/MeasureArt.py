"""Inventory a Blender glTF export: world-space area, authored UV density and skin/material layout."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct

import numpy as np


def image_extent(data):
    if data.startswith(b"\x89PNG\r\n\x1a\n"):
        return struct.unpack_from(">II", data, 16)
    if data.startswith(b"\xff\xd8"):
        cursor = 2
        while cursor + 4 <= len(data):
            if data[cursor] != 255:
                raise ValueError("Invalid JPEG marker")
            marker = data[cursor + 1]
            cursor += 2
            if marker == 255:
                cursor -= 1
                continue
            if marker in (0xD8, 0xD9, 0x01):
                continue
            size = struct.unpack_from(">H", data, cursor)[0]
            if marker in (0xC0, 0xC1, 0xC2, 0xC3):
                h, w = struct.unpack_from(">HH", data, cursor + 3)
                return w, h
            if size < 2:
                break
            cursor += size
    raise ValueError("Unrecognized image")


def matrix(node):
    if "matrix" in node:
        return np.array(node["matrix"]).reshape(4, 4).T
    x, y, z, w = node.get("rotation", [0, 0, 0, 1])
    rot = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                  [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                  [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
    m = np.eye(4)
    m[:3, :3] = rot @ np.diag(node.get("scale", [1, 1, 1]))
    m[:3, 3] = node.get("translation", [0, 0, 0])
    return m


def measure(path):
    data = path.read_bytes()
    json_length = struct.unpack_from("<I", data, 12)[0]
    doc = json.loads(data[20:20 + json_length])
    binary = memoryview(data)[28 + json_length:]

    def accessor(i):
        acc = doc["accessors"][i]
        view = doc["bufferViews"][acc["bufferView"]]
        columns = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[acc["type"]]
        dtype = np.dtype({5121: "u1", 5123: "<u2", 5125: "<u4", 5126: "<f4"}[acc["componentType"]])
        offset = view.get("byteOffset", 0) + acc.get("byteOffset", 0)
        return np.ndarray((acc["count"], columns), dtype, buffer=binary, offset=offset,
                          strides=(view.get("byteStride", dtype.itemsize * columns), dtype.itemsize))
    images = []
    for im in doc.get("images", []):
        view = doc["bufferViews"][im["bufferView"]]
        at = view.get("byteOffset", 0)
        size = view["byteLength"]
        w, h = image_extent(bytes(binary[at:at + size]))
        images.append({"name": im.get("name", ""), "width": w, "height": h, "encodedBytes": size,
                       "virtual": im.get("extras", {}).get("antVirtualTexture", False)})
    counts = {}
    all_tri = 0
    meshes = []

    def visit(index, parent):
        nonlocal all_tri
        node = doc["nodes"][index]
        transform = parent @ matrix(node)
        if "mesh" in node:
            mesh = doc["meshes"][node["mesh"]]
            total = 0
            for prim in mesh["primitives"]:
                attrs = prim["attributes"]
                positions = accessor(attrs["POSITION"]).astype(float)
                ids = accessor(prim["indices"]).reshape(-1, 3) if "indices" in prim else np.arange(len(positions)).reshape(-1, 3)
                pts = (positions @ transform[:3, :3].T)[ids]
                area = .5 * np.linalg.norm(np.cross(pts[:, 1] - pts[:, 0], pts[:, 2] - pts[:, 0]), axis=1).sum()
                mat = doc["materials"][prim["material"]] if "material" in prim else {}
                key = mat.get("name", "Default")
                total += len(ids)
                info = counts.setdefault(key, {"triangles": 0, "surfaceAreaM2": 0.0, "texturedAreaM2": 0.0, "texelArea": 0.0,
                                             "alpha": mat.get("alphaMode", "OPAQUE"), "doubleSided": mat.get("doubleSided", False)})
                info["triangles"] += len(ids)
                info["surfaceAreaM2"] += float(area)
                tex = mat.get("pbrMetallicRoughness", {}).get("baseColorTexture")
                if tex and "TEXCOORD_0" in attrs:
                    im = images[doc["textures"][tex["index"]]["source"]]
                    uv = accessor(attrs["TEXCOORD_0"]).astype(float)[ids]
                    dx, dy = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
                    uv_area = .5 * np.abs(dx[:, 0] * dy[:, 1] - dx[:, 1] * dy[:, 0]).sum()
                    info["texturedAreaM2"] += float(area)
                    info["texelArea"] += float(uv_area) * im["width"] * im["height"]
            meshes.append({"name": node.get("name", ""), "antId": node.get("extras", {}).get("antId"), "triangles": total,
                           "sections": len(mesh["primitives"]), "virtual": node.get("extras", {}).get("antVirtualGeometry", False)})
            all_tri += total
        for child in node.get("children", []):
            visit(child, transform)
    for index in doc["scenes"][doc.get("scene", 0)]["nodes"]:
        visit(index, np.eye(4))
    for info in counts.values():
        area = info["texturedAreaM2"]
        info["albedoTexelsPerMeter"] = math.sqrt(info.pop("texelArea") / area) if area > 0 else None
    return {"glbSHA256": hashlib.sha256(data).hexdigest(), "generator": doc["asset"].get("generator"),
            "triangles": all_tri, "meshNodes": meshes, "materials": counts, "images": images,
            "skins": [{"joints": len(s["joints"]), "inverseBindMatrices": "inverseBindMatrices" in s} for s in doc.get("skins", [])],
            "clips": [clip.get("name") for clip in doc.get("animations", [])]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--glb", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    result = {p.stem: measure(p) for p in sorted(args.glb.glob("*.glb"))}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print({key: item["triangles"] for key, item in result.items()})
