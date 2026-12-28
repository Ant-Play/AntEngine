"""Build Alder Creek collision from the same published glTF triangles used by AntImport."""

import argparse
from collections import defaultdict
from dataclasses import dataclass
import gzip
import hashlib
from itertools import product
import json
import math
import os
from pathlib import Path
import struct
import tempfile

from PrepareArt import PUBLISHED, SAMPLE, write_json


@dataclass(frozen=True)
class TerrainSource:
    group: str
    node: str
    file: str
    asset_id: str
    name: str

    @property
    def asset_path(self):
        return f"asset://Game/Terrain/{self.file}.antheight"


FOOTHILLS = TerrainSource("PublicRealm", "district.horizon.foothills", "Foothills",
                         "44a31eff-a6c5-496b-bf14-4c2be974bc58", "Alder Creek foothill ground")
CEDAR_HEIGHTS = TerrainSource("Hillside", "district.homes.terrain", "CedarHeights",
                             "b9803278-1515-4058-a72e-db09ceac685a", "Cedar Heights garden slopes")
SOURCES = (FOOTHILLS, CEDAR_HEIGHTS)
MAGIC = b"ANTHEIGHT 1\n"
HEADER = struct.Struct("<II6d")
DEFAULT = {(0, 1, 3), (0, 2, 3)}
ALTERNATE = {(0, 1, 2), (1, 2, 3)}
HOLE = 2
XY_TOLERANCE = 0.00003


def accessor(data, gltf, index, fmt, shape, allowed):
    entry = gltf["accessors"][index]
    view = gltf["bufferViews"][entry["bufferView"]]
    component = entry["componentType"]
    if (entry["type"] != shape or component not in allowed or "sparse" in entry or
            entry.get("normalized") or view["buffer"] != 0):
        raise ValueError(f"Unsupported terrain glTF accessor {index}")
    read = struct.Struct("<" + fmt[component])
    stride = view.get("byteStride", read.size)
    count = entry["count"]
    offset = entry.get("byteOffset", 0)
    start = view.get("byteOffset", 0)
    if (count < 1 or stride < read.size or start < 0 or offset < 0 or
            start + view["byteLength"] > len(data) or offset + stride * (count - 1) + read.size > view["byteLength"]):
        raise ValueError(f"Invalid terrain glTF accessor bounds {index}")
    return [read.unpack_from(data, start + offset + i * stride) for i in range(count)]


def source_triangles(payload, source):
    magic, version, size, json_size, json_type = struct.unpack_from("<4sIII4s", payload)
    if magic != b"glTF" or version != 2 or size != len(payload) or json_type != b"JSON":
        raise ValueError(f"Invalid GLB header for {source.group}")
    gltf = json.loads(payload[20:20 + json_size])
    bin_size, bin_type = struct.unpack_from("<I4s", payload, 20 + json_size)
    data = memoryview(payload)[28 + json_size:]
    if bin_size != len(data) or bin_type != b"BIN\0":
        raise ValueError(f"Invalid GLB BIN chunk for {source.group}")
    [(node_index, node)] = [(i, n) for i, n in enumerate(gltf["nodes"]) if n.get("extras", {}).get("antId") == source.node]
    roots = gltf["scenes"][gltf.get("scene", 0)]["nodes"]
    identity = {"translation": [0, 0, 0], "rotation": [0, 0, 0, 1], "scale": [1, 1, 1]}
    if node_index not in roots or "matrix" in node or any(node.get(k, v) != v for k, v in identity.items()):
        raise ValueError(f"{source.node} must be an untransformed export root to match its scene-local mesh")
    positions, triangles = [], []
    for primitive in gltf["meshes"][node["mesh"]]["primitives"]:
        if primitive.get("mode", 4) != 4:
            raise ValueError(f"{source.node} must use visual triangles")
        vertices = accessor(data, gltf, primitive["attributes"]["POSITION"], {5126: "fff"}, "VEC3", {5126})
        indices = accessor(data, gltf, primitive["indices"], {5121: "B", 5123: "H", 5125: "I"}, "SCALAR", {5121, 5123, 5125})
        if len(indices) % 3 or any(index >= len(vertices) for (index,) in indices):
            raise ValueError(f"Invalid {source.node} triangle indices")
        start = len(positions)
        # This is the direction conversion in GltfTranslation.cpp. It swaps Blender X/Y.
        positions.extend((-z, x, y) for x, y, z in vertices)
        triangles.extend(tuple(start + indices[i + j][0] for j in range(3)) for i in range(0, len(indices), 3))
    return positions, triangles


def source_axis(positions, axis):
    coords = sorted({p[axis] for p in positions})
    if len(coords) < 2:
        raise ValueError("A heightfield needs at least two coordinates per axis")
    spacing = (coords[-1] - coords[0]) / (len(coords) - 1)
    error = max(abs(value - (coords[0] + i * spacing)) for i, value in enumerate(coords))
    if error > XY_TOLERANCE:
        raise ValueError(f"Terrain has an irregular sample axis ({error:.6f} m)")
    return coords[0], spacing, {v: i for i, v in enumerate(coords)}, error


@dataclass(frozen=True)
class Terrain:
    width: int
    height: int
    x: float
    y: float
    z: float
    dx: float
    dy: float
    scale: float
    samples: tuple
    flags: bytes

    def point(self, x, y):
        return self.x + self.dx * x, self.y + self.dy * y, self.z + self.scale * self.samples[y * self.width + x]

    def flag(self, x, y):
        return self.flags[y * (self.width - 1) + x]

    def ground_at(self, x, y):
        u, v = (x - self.x) / self.dx, (y - self.y) / self.dy
        if not (0 <= u <= self.width - 1 and 0 <= v <= self.height - 1):
            return None
        col, row = min(int(u), self.width - 2), min(int(v), self.height - 2)
        u, v, flag = u - col, v - row, self.flag(col, row)
        if flag & HOLE:
            return None
        a, b, c, d = (self.point(col + i, row + j)[2] for i, j in ((0, 0), (1, 0), (0, 1), (1, 1)))
        if flag & 1:
            return a + (b - a) * u + (c - a) * v if u + v <= 1 else d + (c - d) * (1 - u) + (b - d) * (1 - v)
        return a + (b - a) * u + (d - b) * v if v <= u else a + (d - c) * u + (c - a) * v

    def encode(self):
        return (MAGIC + HEADER.pack(self.width, self.height, self.x, self.y, self.z, self.dx, self.dy, self.scale) +
                struct.pack(f"<{len(self.samples)}H", *self.samples) + self.flags)


def mesh_grid(payload, source):
    positions, triangles = source_triangles(payload, source)
    if any(not all(math.isfinite(v) for v in point) for point in positions):
        raise ValueError(f"{source.node} has nonfinite vertices")
    x, dx, xi, error_x = source_axis(positions, 0)
    y, dy, yi, error_y = source_axis(positions, 1)
    width, height = len(xi), len(yi)
    indices = [(xi[px], yi[py]) for px, py, _ in positions]
    elevations = {}
    for key, (_, _, z) in zip(indices, positions):
        if elevations.setdefault(key, z) != z:
            raise ValueError(f"{source.node} has multiple heights at grid sample {key}")
    if len(elevations) != width * height:
        raise ValueError(f"{source.node} is missing height samples")
    cells = defaultdict(set)
    for tri in triangles:
        coords = [indices[p] for p in tri]
        cx, cy = min(p[0] for p in coords), min(p[1] for p in coords)
        if max(p[0] for p in coords) != cx + 1 or max(p[1] for p in coords) != cy + 1:
            raise ValueError(f"{source.node}: triangle crosses more than one cell or is degenerate")
        corners = tuple(sorted(px - cx + 2 * (py - cy) for px, py in coords))
        if len(set(corners)) != 3 or corners in cells[cx, cy]:
            raise ValueError(f"{source.node}: degenerate or duplicate triangle at {(cx, cy)}")
        cells[cx, cy].add(corners)
    flags = bytearray([HOLE] * ((width - 1) * (height - 1)))
    for (cx, cy), topology in cells.items():
        if topology not in (DEFAULT, ALTERNATE):
            raise ValueError(f"{source.node}: uncovered half-cell or incompatible diagonal at {(cx, cy)}")
        flags[cy * (width - 1) + cx] = int(topology == ALTERNATE)
    low, high = min(elevations.values()), max(elevations.values())
    scale = (high - low) / 65535 if high > low else 1.0
    samples = tuple(round((elevations[ix, iy] - low) / scale) for iy in range(height) for ix in range(width))
    terrain = Terrain(width, height, x, y, low, dx, dy, scale, samples, bytes(flags))

    # Check every source position and four interior barycentric positions in every source triangle.
    z_error = max(abs(p[2] - terrain.point(*i)[2]) for p, i in zip(positions, indices))
    triangle_error = 0.0
    for tri in triangles:
        verts = [positions[p] for p in tri]
        for weights in ((1 / 3, 1 / 3, 1 / 3), (.60, .25, .15), (.15, .60, .25), (.25, .15, .60)):
            px, py, pz = (sum(w * v[axis] for w, v in zip(weights, verts)) for axis in range(3))
            actual = terrain.ground_at(px, py)
            if actual is None:
                raise ValueError(f"{source.node}: collision hole at visual point {(px, py, pz)}")
            triangle_error = max(triangle_error, abs(actual - pz))
    if z_error > scale / 2 + 1e-9 or triangle_error > scale / 2 + XY_TOLERANCE:
        raise ValueError(f"{source.node}: collision differs from visual triangles by {triangle_error:.6f} m")
    report = {"sourceNode": source.node, "sourceGLBSHA256": hashlib.sha256(payload).hexdigest(),
              "collisionSHA256": hashlib.sha256(terrain.encode()).hexdigest(),
              "samplesXY": [width, height], "spacingXY": [dx, dy], "localMinXY": [x, y],
              "localMaxXY": list(terrain.point(width - 1, height - 1)[:2]), "localHeightRange": [low, high],
              "sourcePositions": len(positions), "sourceTriangles": len(triangles),
              "defaultDiagonals": flags.count(0), "alternateDiagonals": flags.count(1), "holeCells": flags.count(HOLE),
              "maxAxisErrorMeters": [error_x, error_y], "maxVertexHeightErrorMeters": z_error,
              "triangleInteriorProbes": 4 * len(triangles), "maxTriangleHeightErrorMeters": triangle_error}
    return terrain, report


def boundary_boxes(field):
    """Return world-aligned rail volumes on occupied outer edges of the foothill mesh."""
    last_x, last_y = field.width - 1, field.height - 1
    for axis, length, span in ((0, last_x, last_y), (1, last_y, last_x)):
        for side in (0, span):
            cell_side = min(side, span - 1)
            points = [field.point(i, side) if axis == 0 else field.point(side, i) for i in range(length + 1)]
            flags = [field.flag(i, cell_side) if axis == 0 else field.flag(cell_side, i) for i in range(length)]
            start = 0
            while start < length:
                if flags[start] & HOLE:
                    start += 1
                    continue
                end = start + 1
                low, high = sorted((points[start][2], points[end][2]))
                # A box spans several consecutive samples only while their total relief stays under 65 cm.
                while end < length and not (flags[end] & HOLE):
                    z = points[end + 1][2]
                    next_low, next_high = min(low, z), max(high, z)
                    if next_high - next_low > .65:
                        break
                    end += 1
                    low, high = next_low, next_high
                first, last = points[start], points[end]
                center = [(a + b) / 2 for a, b in zip(first, last)]
                delta = .12 if side else -.12
                center[1 - axis] += delta
                center[2] = (low - .3 + high + 1.2) / 2
                half = [.12, .12, (high + 1.2 - low + .3) / 2]
                half[axis] = (last[axis] - first[axis]) / 2
                yield center, half
                start = end


def cedar_coverage(fields, region):
    cedar = fields[CEDAR_HEIGHTS]
    base = fields[FOOTHILLS]
    origin = region["Origin"]
    center = region.get("StreamingCenter", origin)
    last_x, last_y = cedar.width - 1, cedar.height - 1
    x0, y0, _ = cedar.point(0, 0)
    x1, y1, _ = cedar.point(last_x, last_y)
    local_extents = ((x0, x1), (y0, y1), (cedar.z, cedar.z + max(cedar.samples) * cedar.scale))
    corners = [tuple(p + o for p, o in zip(local, origin)) for local in product(*local_extents)]
    coverage = max(math.dist(corner, center) for corner in corners)
    margin = region["LoadRadius"] - coverage
    edges = [cedar.point(ix, iy)[2] for ix in (0, last_x) for iy in range(cedar.height)]
    edges.extend(cedar.point(ix, iy)[2] for iy in (0, last_y) for ix in range(cedar.width))
    edge_maximum = max(edges) + origin[2]
    return {"worldMin": list(corners[0]), "worldMax": list(corners[-1]), "streamingCenter": center,
            "loadRadiusMeters": region["LoadRadius"], "unloadRadiusMeters": region["UnloadRadius"],
            "farthestBoundingCornerMeters": coverage, "minimumPrefetchMarginMeters": margin,
            "highestTerrainEdgeZ": edge_maximum, "persistentFoothillsMinimumZ": base.z}


def write_payload(path, payload):
    if path.is_file() and path.read_bytes() == payload:
        return
    with tempfile.NamedTemporaryFile(dir=path.parent, prefix=".terrain-", delete=False) as file:
        pending = Path(file.name)
    try:
        pending.write_bytes(payload)
        os.replace(pending, path)
    finally:
        pending.unlink(missing_ok=True)


def materialize(content, art=None, verify=False):
    directory = content / "Terrain"
    if not verify:
        directory.mkdir(parents=True, exist_ok=True)
    fields, reports = {}, {}
    published = json.loads((PUBLISHED / "manifest.json").read_bytes())["Assets"] if art is None else {}
    for source in SOURCES:
        if art is None:
            record = published[source.group]
            with gzip.open(PUBLISHED / record["archive"], "rb") as archive:
                payload = archive.read()
            if hashlib.sha256(payload).hexdigest() != record["glbSHA256"]:
                raise ValueError(f"Published mesh checksum mismatch for {source.group}")
        else:
            payload = (art / "glb" / (source.group + ".glb")).read_bytes()
        field, report = mesh_grid(payload, source)
        native = directory / (source.file + ".antheight")
        metadata = native.with_suffix(".antmeta")
        tags = {"DisplayName": source.name, "SourceMeshKey": "mesh:" + source.node}
        native_payload = field.encode()
        meta_payload = {"Dependencies": [], "FileVersion": 1, "Id": source.asset_id, "Tags": tags, "Type": "Heightfield"}
        if verify:
            if native.read_bytes() != native_payload or json.loads(metadata.read_bytes()) != meta_payload:
                raise ValueError(f"{native} does not agree with the published GLB and metadata")
        else:
            write_payload(native, native_payload)
            if not metadata.is_file() or json.loads(metadata.read_bytes()) != meta_payload:
                write_json(metadata, meta_payload)
        fields[source], reports[source.group] = field, report
    return fields, reports


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--art", type=Path, help="BuildTown art cache. Defaults to the checked-in Published GLBs.")
    parser.add_argument("--content", type=Path, default=SAMPLE / "Content")
    parser.add_argument("--verify", action="store_true", help="Check checked-in heightfields and metadata byte-for-byte.")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    fields, receipts = materialize(args.content, args.art, args.verify)
    receipts[FOOTHILLS.group]["perimeterBoxes"] = len(list(boundary_boxes(fields[FOOTHILLS])))
    config = json.loads((SAMPLE / "Config/regions.json").read_bytes())
    region = next(item for item in config["Regions"] if item["Scene"].endswith("/CedarHeights.antscene"))
    coverage = cedar_coverage(fields, region)
    if coverage["minimumPrefetchMarginMeters"] < 3 or coverage["highestTerrainEdgeZ"] > coverage["persistentFoothillsMinimumZ"]:
        raise ValueError("Cedar Heights needs a three-meter load margin and an outer edge below persistent ground")
    receipts[CEDAR_HEIGHTS.group]["regionCoverage"] = coverage
    if args.report:
        write_json(args.report, receipts)
    else:
        print(json.dumps(receipts, indent=2))
