"""Place measured, approved CC0 reference meshes in metres. No scripts or scene links are loaded."""

from pathlib import Path
from collections import defaultdict
import numpy as np
import json, hashlib
import bpy
from mathutils import Quaternion, Vector, Matrix
from Surface import SOURCES, packed, image_pixels, png


class Stock:
    def __init__(self, palette, maps, sources=SOURCES, *, thin_panes=()):
        self.palette = palette
        self.maps = maps
        self.sources = sources
        self.thin_panes = frozenset(thin_panes)
        self.data = {}
        self.materials = {}
        self.jobs = defaultdict(list)

    def load(self, name):
        if name in self.data:
            return self.data[name]
        record = self.sources[name]["files"]

        def asset(item):
            src = self.maps.raw / item["file"]
            if hashlib.sha256(src.read_bytes()).hexdigest() != item["sha256"]:
                raise ValueError(src)
            return src

        files = {v["file"]: asset(v) for v in record.values()}
        doc = json.loads(files[record["mesh"]["file"]].read_bytes())
        buffers = [files[Path(x["uri"]).name].read_bytes() for x in doc["buffers"]]

        def array(i):
            a = doc["accessors"][i]
            v = doc["bufferViews"][a["bufferView"]]
            order = {"VEC3": 3, "VEC2": 2, "SCALAR": 1}[a["type"]]
            dtype = np.dtype({5126: "<f4", 5125: "<u4", 5123: "<u2", 5121: "u1"}[a["componentType"]])
            shape = (a["count"], order)
            offset = v.get("byteOffset", 0) + a.get("byteOffset", 0)
            return np.ndarray(
                shape,
                dtype,
                buffers[v["buffer"]],
                offset,
                (v.get("byteStride", order * dtype.itemsize), dtype.itemsize),
            ).copy()

        def image_key(ref):
            tex = doc["textures"][ref["index"]]["source"]
            return files[Path(doc["images"][tex]["uri"]).name]

        slots = []
        for i, source in enumerate(doc["materials"]):
            # Appliance windows use the same thin, tinted pane as the shopfront.
            # The base colour texture in these glTFs shares storage with opaque parts.
            if source.get("alphaMode") == "BLEND" and name in self.thin_panes:
                pane = self.palette.plain("Study " + name + " pane " + str(i),
                                          (0.125, 0.155, 0.149), 0.118, 0.042, double=True)
                pane["antThinGlass"] = True
                pane.node_tree.nodes["Principled BSDF"].inputs["Alpha"].default_value = 0.19
                pane.diffuse_color = (0.125, 0.155, 0.149, 0.19)
                slots.append(pane)
                continue
            block = source["pbrMetallicRoughness"]
            title = "capture." + name + "." + str(i)
            paths = [self.maps.root / (title + "." + tag + ".png") for tag in ["color", "norm", "orm"]]
            masked = source.get("alphaMode") == "MASK"
            if not all(p.exists() for p in paths):
                base = image_pixels(image_key(block["baseColorTexture"]))
                normals = image_pixels(image_key(source["normalTexture"]))
                orm = image_pixels(image_key(block["metallicRoughnessTexture"]))
                orm[:, :, 2] *= block.get("metallicFactor", 1.0)
                if masked:
                    key = "leaves_alpha" if name == "potted_plant_02" else "Alpha"
                    alpha = image_pixels(asset(record[key]))[:, :, 0]
                    base = np.dstack((base, alpha))
                for path, tex in zip(paths, (base, normals, orm)):
                    png(path, packed(tex))
            mat = self.palette.plain(
                "Study " + name + " " + str(i), (1, 1, 1), 0.7, 0, double=source.get("doubleSided", False)
            )
            self.maps.apply(mat, None, vt=not masked, files=paths, mask=masked)
            if masked:
                mat["antDiffuseWrap"] = 0.39
            slots.append(mat)
        shapes = {}

        def gather(k, parent):
            node = doc["nodes"][k]
            x, y, z, w = node.get("rotation", (0, 0, 0, 1))
            model = parent @ Matrix.LocRotScale(
                Vector(node.get("translation", (0, 0, 0))),
                Quaternion((w, x, y, z)),
                Vector(node.get("scale", (1, 1, 1))),
            )
            if "mesh" in node:
                for chunk in doc["meshes"][node["mesh"]]["primitives"]:
                    assert chunk.get("mode", 4) == 4
                    attrib = chunk["attributes"]
                    pos = array(attrib["POSITION"])
                    nor = array(attrib["NORMAL"])
                    m = np.array(model.to_3x3(), dtype=np.float32)
                    v = pos @ m.T + np.array(model.translation, dtype=np.float32)
                    n = nor @ np.linalg.inv(m)
                    uv = array(attrib["TEXCOORD_0"])
                    uv[:, 1] = 1 - uv[:, 1]
                    tris = array(chunk["indices"]).reshape(-1, 3).astype(np.int32)
                    if model.to_3x3().determinant() < 0:
                        tris = tris[:, ::-1]
                    shapes.setdefault(k, []).append((v, n, uv, tris, slots[chunk["material"]]))
            for child in node.get("children", []):
                gather(child, model)

        gltf_to_z = Matrix(((1, 0, 0, 0), (0, 0, -1, 0), (0, 1, 0, 0), (0, 0, 0, 1)))
        for k in doc["scenes"][doc.get("scene", 0)]["nodes"]:
            gather(k, gltf_to_z)
        self.data[name] = shapes
        return shapes

    def place(self, batch, name, at, span, yaw=0, variant=None, tilt=(0, 0), axis="width", use=None):
        shapes = self.load(name)
        selected = list(shapes) if variant is None else [list(shapes)[variant % len(shapes)]]
        chunks = [c for k in selected for c in shapes[k] if use is None or k in use]
        rot = np.array(
            Matrix.Rotation(yaw, 3, "Z") @ Matrix.Rotation(tilt[0], 3, "X") @ Matrix.Rotation(tilt[1], 3, "Y"),
            np.float32,
        )
        bounds = np.concatenate([v for v, *_ in chunks])
        size = np.ptp(bounds, axis=0)
        scale = span / (size[2] if axis == "height" else max(size[:2]))
        box = bounds @ rot.T
        offset = (box.min(0) + box.max(0)) * 0.5
        offset[2] = box[:, 2].min()
        for v, n, uv, tris, mat in chunks:
            self.jobs[batch].append(((v @ rot.T - offset) * scale + at, n @ rot.T, uv, tris, mat))
        return np.ptp(box, axis=0) * scale

    def flush(self, collection, key, title, vg=True, replace=None):
        groups = self.jobs.pop(key)
        materials = []
        indices, faces = [], []
        start = 0
        for v, n, uv, tris, mat in groups:
            if mat not in materials:
                materials.append(mat)
            indices.append(np.full(len(tris), materials.index(mat), np.int32))
            faces.append(tris + start)
            start += len(v)
        xyz, normals, uv = [np.vstack([g[i] for g in groups]).astype(np.float32) for i in range(3)]
        corners = np.concatenate(faces).ravel()
        mesh = bpy.data.meshes.new(title)
        mesh.vertices.add(start)
        mesh.vertices.foreach_set("co", xyz.ravel())
        mesh.loops.add(len(corners))
        mesh.loops.foreach_set("vertex_index", corners)
        mesh.polygons.add(len(corners) // 3)
        mesh.polygons.foreach_set("loop_start", np.arange(0, len(corners), 3, dtype=np.int32))
        for m in materials:
            mesh.materials.append(m)
        mesh.polygons.foreach_set("material_index", np.concatenate(indices))
        mesh.polygons.foreach_set("use_smooth", np.ones(len(corners) // 3, dtype=bool))
        mesh.update(calc_edges=True)
        mesh.uv_layers.new(name="Source UV").data.foreach_set("uv", uv[corners].ravel())
        normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-6)
        mesh.normals_split_custom_set_from_vertices(normals.tolist())
        if replace is None:
            obj = bpy.data.objects.new(title, mesh)
            collection.objects.link(obj)
            obj["antId"] = key
        else:
            obj = replace
            obj.data = mesh
        if vg:
            obj["antVirtualGeometry"] = True
        print(key, "triangles", len(corners) // 3, flush=True)
        return obj
