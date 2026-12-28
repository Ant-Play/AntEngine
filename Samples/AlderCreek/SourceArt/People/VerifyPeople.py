"""Validate the GLB export contract without importing or running AntEngine."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct


ROLE_CLIPS = {"Nora": "ServeTray", "June": "FramePhotograph", "Tess": "Welcome"}
TYPES = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
COMPONENTS = {5120: "b", 5121: "B", 5122: "h", 5123: "H", 5125: "I", 5126: "f"}


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


class Glb:
    def __init__(self, path):
        raw = path.read_bytes()
        header, version, size = struct.unpack_from("<4sII", raw)
        require(header == b"glTF" and version == 2 and size == len(raw), "invalid GLB header")
        json_size, name = struct.unpack_from("<I4s", raw, 12)
        require(name == b"JSON", "GLB is missing its JSON chunk")
        self.data = json.loads(raw[20:20 + json_size])
        start = 20 + json_size
        buffer_size, name = struct.unpack_from("<I4s", raw, start)
        require(name == b"BIN\0" and start + 8 + buffer_size == len(raw), "invalid GLB buffer")
        self.buffer = memoryview(raw)[start + 8:]

    def accessor(self, index):
        accessor = self.data["accessors"][index]
        view = self.data["bufferViews"][accessor["bufferView"]]
        unpack = struct.Struct("<" + COMPONENTS[accessor["componentType"]] * TYPES[accessor["type"]])
        begin = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        pitch = view.get("byteStride", unpack.size)
        count = accessor["count"]
        require(begin + pitch * (count - 1) + unpack.size <= len(self.buffer), "invalid accessor bounds")
        for row in range(count):
            yield unpack.unpack_from(self.buffer, begin + row * pitch)


def inspect_character(name, path, blend):
    glb = Glb(path)
    data = glb.data
    require(len(data["meshes"]) == 1 and len(data["skins"]) == 1, f"{name}: expected one mesh with one skin")
    require(not data.get("extensionsRequired"), f"{name}: unsupported required extension")
    nodes = data["nodes"]
    render_node = next(node for node in nodes if "mesh" in node)
    require(render_node["extras"]["antId"] == f"alder-creek.people.{name.lower()}.resident", f"{name}: unstable antId")
    joints = set(data["skins"][0]["joints"])
    ancestors = {child: parent for parent, node in enumerate(nodes) for child in node.get("children", [])}
    palette = set(joints)
    for index in joints:
        while index in ancestors:
            index = ancestors[index]
            palette.add(index)
    gaze = {"blink_l", "blink_r", "gaze_l", "gaze_r"}
    expression = {"jaw", "smile_l", "smile_r", "brow_l", "brow_r"}
    face = gaze | expression
    if name == "Nora":
        face.add("service_tray")
    face_nodes = {index: nodes[index]["name"] for index in joints if nodes[index]["name"] in face}
    require(len(joints) == (63 if name == "Nora" else 62) and len(palette) <= 64 and set(face_nodes.values()) == face,
            f"{name}: joint, facial control or ancestor limit")
    weighted = {key: 0 for key in face}
    face_slots = {slot: face_nodes[index] for slot, index in enumerate(data["skins"][0]["joints"]) if index in face_nodes}
    root = next(index for index in joints if nodes[index]["name"] == "Root")
    joints_count = len(joints)
    max_influences = 0
    vertices = 0
    triangles = 0
    bounds_min = [float("inf")] * 3
    bounds_max = [float("-inf")] * 3
    for primitive in data["meshes"][0]["primitives"]:
        require(primitive.get("mode", 4) == 4 and not primitive.get("targets"), f"{name}: invalid primitive or morph targets")
        stream = primitive["attributes"]
        require({"POSITION", "NORMAL", "TANGENT", "TEXCOORD_0", "JOINTS_0", "WEIGHTS_0"} <= set(stream),
                f"{name}: required geometry stream missing")
        require("JOINTS_1" not in stream and "WEIGHTS_1" not in stream, f"{name}: excess vertex weights")
        counted = 0
        if "indices" in primitive:
            triangles += data["accessors"][primitive["indices"]]["count"] // 3
        for weights, joints_row, normal, tangent, position in zip(
                *(glb.accessor(stream[key]) for key in ("WEIGHTS_0", "JOINTS_0", "NORMAL", "TANGENT", "POSITION")), strict=True):
            require(all(math.isfinite(value) and 0 <= value <= 1 for value in weights) and abs(sum(weights) - 1) < 1e-4,
                    f"{name}: invalid weight normalization")
            require(all(0 <= joint < joints_count for joint in joints_row), f"{name}: invalid joint palette")
            for slot, weight in zip(joints_row, weights):
                if slot in face_slots and weight > .02:
                    weighted[face_slots[slot]] += 1
            max_influences = max(max_influences, sum(weight > 0 for weight in weights))
            require(abs(tangent[3]) == 1 and sum(t*t for t in tangent[:3]) > 0.5 and sum(n*n for n in normal) > 0.5,
                    f"{name}: invalid tangent or normal")
            for axis, point in enumerate(position):
                require(math.isfinite(point), f"{name}: non-finite geometry")
                bounds_min[axis] = min(bounds_min[axis], point)
                bounds_max[axis] = max(bounds_max[axis], point)
            counted += 1
        vertices += counted
    require(max_influences <= 4, f"{name}: exceeds four weights")
    require(min(weighted.values()) >= 10, f"{name}: missing facial weights {weighted}")

    clips = {}
    for clip in data["animations"]:
        name_in_file = clip["name"]
        end = 0.0
        moving_joints = set()
        animated_face = set()
        for channel in clip["channels"]:
            sampler = clip["samplers"][channel["sampler"]]
            target = channel["target"]
            require(target["path"] in {"translation", "rotation", "scale"}, f"{name}: unsupported animation channel")
            require(sampler.get("interpolation", "LINEAR") in {"LINEAR", "STEP"}, f"{name}: unsupported interpolation")
            times = [time[0] for time in glb.accessor(sampler["input"])]
            require(all(t1 > t0 for t0, t1 in zip(times, times[1:])), f"{name}: unordered animation timing")
            samples = list(glb.accessor(sampler["output"]))
            if any(sample != samples[0] for sample in samples[1:]):
                moving_joints.add(target["node"])
            if target["node"] in face_nodes and max(max(v) - min(v) for v in zip(*samples)) > .001:
                animated_face.add(face_nodes[target["node"]])
            if name_in_file == "WalkInPlace" and target["node"] == root and target["path"] == "translation":
                require(all(abs(sample[0] - samples[0][0]) < 1e-4 and abs(sample[2] - samples[0][2]) < 1e-4
                            for sample in samples), f"{name}: walk includes root translation in the ground plane")
            end = max(end, times[-1])
        goal = {"WalkInPlace": 1.2, "ServeTray": 5.0}.get(name_in_file, 2.0)
        require(abs(end - goal) < 1e-5 and len(moving_joints) > 8, f"{name}: wrong clip duration or missing motion")
        expected_face = {"gaze_l", "gaze_r"} if name_in_file == "WalkInPlace" else gaze.copy()
        if name_in_file in ("Talk", ROLE_CLIPS[name]):
            expected_face |= expression
        if name_in_file == "ServeTray":
            expected_face.add("service_tray")
        require(expected_face <= animated_face, f"{name}: incomplete eye animation in {name_in_file}")
        clips[name_in_file] = {"seconds": round(end, 3), "animatedNodes": len(moving_joints),
                               "facialControls": sorted(animated_face)}
    optics = [m.get("extras", {}) for m in data["materials"]]
    require(sum(m.get("antIrisDepth", 0) > 0 for m in optics) == 1 and
            sum(m.get("antFiberAnisotropy", 0) > 0 for m in optics) >= 4,
            f"{name}: missing corneal or fibre response")
    require(set(clips) == {"Idle", "WalkInPlace", "Talk", ROLE_CLIPS[name]}, f"{name}: missing or unexpected clips")
    masked = [mat["name"] for mat in data["materials"] if mat.get("alphaMode", "OPAQUE") == "MASK"]
    require(len(masked) >= 3 and all(mat.get("alphaMode", "OPAQUE") in {"OPAQUE", "MASK"} for mat in data["materials"]),
            f"{name}: hair, brow, or lash mask missing, or unsupported alpha mode")
    require(all("bufferView" in image and "uri" not in image for image in data["images"]), f"{name}: external texture dependency")
    return {"assetId": render_node["extras"]["antId"], "glbSha256": sha256(path), "blendSha256": sha256(blend),
            "vertices": vertices, "triangles": triangles, "materials": len(data["materials"]), "faceWeights": weighted,
            "textures": len(data["images"]), "joints": joints_count, "jointsIncludingAncestors": len(palette),
            "maxWeights": max_influences, "maskMaterials": masked, "clips": clips,
            "boundsMin": [round(value, 5) for value in bounds_min], "boundsMax": [round(value, 5) for value in bounds_max]}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--glb", type=Path, required=True)
    parser.add_argument("--blends", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    objects = {name: inspect_character(name, args.glb / (name + ".glb"), args.blends / (name + ".blend")) for name in ROLE_CLIPS}
    output = json.dumps(objects, indent=2) + "\n"
    args.report.write_text(output, encoding="utf-8")
    print(output, end="")


if __name__ == "__main__":
    main()
