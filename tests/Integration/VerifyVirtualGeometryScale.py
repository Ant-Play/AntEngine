"""Verify cooked VG geometry and compare completed runtime selection windows."""

import argparse
import hashlib
import json
import math
from pathlib import Path
from statistics import median
from struct import Struct


U32 = Struct("<I")
CLUSTER = Struct("<6f2I")
LOD = Struct("<3If")
GROUP = Struct("<4If")
MAX_GROUP_CLUSTERS = 16
MAX_GROUP_LEVELS = 8


def require(condition, message):
    if not condition:
        raise ValueError(message)


def orthographic_cuts(cluster_lods, groups, model_span, widths, pixel_error):
    results = []
    for width in widths:
        leaf_error = pixel_error * model_span / width
        group_error = leaf_error / math.sqrt(2)
        leaf_ends = [0]
        for lods in cluster_lods:
            indices = next((indices for indices, error in lods if error <= leaf_error), lods[-1][0])
            leaf_ends.append(leaf_ends[-1] + indices)
        roots = []
        for first, stop, indices, error, level in groups:
            leaf_indices = leaf_ends[stop] - leaf_ends[first]
            saved = 0
            level_triangles = [0] * MAX_GROUP_LEVELS
            while roots and roots[-1][1] > first:
                _, _, child_saved, child_levels = roots.pop()
                saved += child_saved
                for i, triangles in enumerate(child_levels):
                    level_triangles[i] += triangles
            if error <= group_error:
                saved = leaf_indices - indices
                level_triangles = [0] * MAX_GROUP_LEVELS
                level_triangles[level - 1] = indices // 3
            roots.append((first, stop, saved, level_triangles))
        results.append({
            "dominantSpanPixels": width,
            "pixelError": pixel_error,
            "selectedTriangles": (leaf_ends[-1] - sum(root[2] for root in roots)) // 3,
            "groupLodTriangles": [sum(root[3][i] for root in roots) for i in range(MAX_GROUP_LEVELS)],
        })
    return results


def inspect_index(path, pixel_widths=(), pixel_error=1.4):
    data = path.read_bytes()
    magic = data[:12]
    require(magic in (b"ANTVIRTUAL1\n", b"ANTVIRTUAL2\n", b"ANTVIRTUAL3\n"),
            f"{path}: invalid virtual asset index")
    nested = magic == b"ANTVIRTUAL3\n"
    offset = len(magic)

    def read(layout):
        nonlocal offset
        require(offset + layout.size <= len(data), f"{path}: truncated virtual geometry index")
        result = layout.unpack_from(data, offset)
        offset += layout.size
        return result

    page_count, = read(U32)
    require(0 < page_count <= (1 << 20) and offset + 36 * page_count <= len(data),
            f"{path}: invalid page count")
    sizes = []
    for _ in range(page_count):
        sizes.append(read(U32)[0])
        offset += 32  # SHA-256 for this page.
    payload = path.with_suffix(".antvpages")
    require(sum(sizes) == payload.stat().st_size, f"{payload}: payload size disagrees with descriptors")

    cluster_count, = read(U32)
    require(0 < cluster_count <= page_count, f"{path}: invalid geometry cluster count")
    cursor = 0
    source_triangles = 0
    coarse_indices = []
    coarse_errors = []
    coarse_end = [0]
    vertex_end = [0]
    sections = []
    lod_triangles = [0] * 4
    lod_count_histogram = [0] * 4
    cluster_lods = []
    model_min = [math.inf] * 3
    model_max = [-math.inf] * 3
    for _ in range(cluster_count):
        *bounds, section, lod_count = read(CLUSTER)
        require(1 <= lod_count <= 4 and all(math.isfinite(v) for v in bounds) and
                all(bounds[axis] <= bounds[axis + 3] for axis in range(3)) and
                (not sections or section >= sections[-1]), f"{path}: invalid cluster")
        sections.append(section)
        lod_count_histogram[lod_count - 1] += 1
        lods = []
        if pixel_widths:
            for axis in range(3):
                model_min[axis] = min(model_min[axis], bounds[axis])
                model_max[axis] = max(model_max[axis], bounds[axis + 3])
        previous_indices, previous_error = 0, math.inf
        for tier in range(lod_count):
            page, vertices, indices, error = read(LOD)
            require(page == cursor and cursor < page_count and 0 < vertices <= 288 and
                    previous_indices < indices <= 288 and indices % 3 == 0 and
                    0 <= error <= previous_error and sizes[page] == 48 * vertices + 4 * indices,
                    f"{path}: invalid geometry LOD")
            lod_triangles[tier] += indices // 3
            if tier == 0:
                coarse_indices.append(indices)
                coarse_errors.append(error)
                coarse_end.append(coarse_end[-1] + indices)
                vertex_end.append(vertex_end[-1] + vertices)
            previous_indices, previous_error = indices, error
            if pixel_widths:
                lods.append((indices, error))
            cursor += 1
        require(previous_error == 0, f"{path}: missing source geometry tier")
        source_triangles += previous_indices // 3
        if pixel_widths:
            cluster_lods.append(lods)
    require(cursor == page_count, f"{path}: extra unreferenced geometry pages")

    groups = []
    roots = []
    group_triangles = [0] * MAX_GROUP_LEVELS
    group_count_by_level = [0] * MAX_GROUP_LEVELS
    proxy_indices = 0
    deepest_level = 0
    end_cluster = 0
    if magic != b"ANTVIRTUAL1\n":
        group_count, = read(U32)
        require(0 < group_count <= cluster_count // (2 if nested else 4), f"{path}: invalid geometry group count")
        for _ in range(group_count):
            first, count, first_index, indices, error = read(GROUP)
            stop = first + count
            require(stop >= end_cluster and (nested or first >= end_cluster) and count >= 4 and
                    (nested or count <= MAX_GROUP_CLUSTERS) and stop <= cluster_count and
                    sections[first] == sections[stop - 1] and first_index == proxy_indices and
                    indices > 0 and indices % 3 == 0 and math.isfinite(error) and
                    error >= max(coarse_errors[first:stop]), f"{path}: invalid geometry group")
            leaf_indices = coarse_end[stop] - coarse_end[first]
            child_indices = leaf_indices
            level = 1
            while roots and roots[-1][1] > first:
                child_first, child_stop, child_indices_count, child_error, child_level = roots.pop()
                require(child_first >= first and child_stop <= stop and child_stop - child_first < count and
                        child_error <= error, f"{path}: invalid nested geometry group")
                child_indices -= coarse_end[child_stop] - coarse_end[child_first] - child_indices_count
                level = max(level, child_level + 1)
            require(indices < child_indices, f"{path}: group does not reduce its children")
            require(level <= MAX_GROUP_LEVELS, f"{path}: group exceeds maximum hierarchy depth")
            groups.append((first, stop, indices, error, level))
            roots.append((first, stop, indices, error, level))
            group_triangles[level - 1] += indices // 3
            group_count_by_level[level - 1] += 1
            deepest_level = max(deepest_level, level)
            proxy_indices += indices
            end_cluster = stop
        for first, stop, indices, _, _ in groups:
            for _ in range(indices):
                vertex, = read(U32)
                require(vertex_end[first] <= vertex < vertex_end[stop],
                        f"{path}: group index crosses its child vertex range")
    require(offset == len(data), f"{path}: trailing virtual asset index bytes")
    covered_indices = sum(coarse_end[stop] - coarse_end[first] for first, stop, *_ in roots)
    root_indices = sum(indices for _, _, indices, _, _ in roots)
    result = {
        "index": str(path.resolve()),
        "magic": magic.decode().strip(),
        "indexSha256": hashlib.sha256(data).hexdigest(),
        "sourceTriangles": source_triangles,
        "leafFallbackTriangles": sum(coarse_indices) // 3,
        "groupFallbackTriangles": root_indices // 3,
        "allGroupAlternativeTriangles": proxy_indices // 3,
        "groupChildFallbackTriangles": covered_indices // 3,
        "coarsestCutTriangles": (sum(coarse_indices) - covered_indices + root_indices) // 3,
        "leafClusters": cluster_count,
        "groups": len(groups),
        "rootGroups": len(roots),
        "groupLevels": deepest_level,
        "groupCountsByLevel": group_count_by_level,
        "groupTrianglesByLevel": group_triangles,
        "lodTrianglesByTier": lod_triangles,
        "clusterLodCountHistogram": lod_count_histogram,
        "pages": page_count,
        "payloadBytes": payload.stat().st_size,
    }
    if pixel_widths:
        model_span = max(upper - lower for lower, upper in zip(model_min, model_max))
        require(model_span > 0, f"{path}: no measurable model extent")
        result["orthographicCuts"] = orthographic_cuts(cluster_lods, groups, model_span, pixel_widths, pixel_error)
    return result


def inspect_window(window, name):
    path, first, last = window
    timing = json.loads(Path(path).read_bytes())
    render = timing["renderFeatures"]
    capacity = render["geometryPageBudget"]
    require(timing["success"] and render["vg"] and capacity > 0, f"{name}: expected successful VG runtime timing")
    first, last = int(first), int(last)
    require(0 < first <= last, f"{name}: invalid frame range")
    captures = {}
    for frame in render["frames"]:
        if not (first <= frame["frame"] <= last):
            continue
        stats = frame["virtualResources"]
        feedback_frame = stats["feedbackFrame"]
        if not feedback_frame:
            continue
        if "currentView" in stats:
            require(feedback_frame <= stats["currentView"], f"{name}: feedback completed before its view was recorded")
        require(stats["geometryResidentPages"] <= capacity and stats["geometryAdmittedPages"] <= capacity,
                f"{name}: physical page budget exceeded")
        require(stats["geometryCandidateClusters"] <= stats["geometryInputClusters"] and
                stats["shadowGeometryCandidateClusters"] <= stats["shadowGeometryInputClusters"],
                f"{name}: candidate count exceeds the source cluster count")
        require(stats["geometryFeedbackBytes"] == 4 * (stats["geometryCandidateClusters"] +
                stats["shadowGeometryCandidateClusters"]), f"{name}: invalid geometry feedback byte count")
        require(stats["geometrySelectedTriangles"] == sum(stats["geometrySelectedLodTriangles"]) +
                stats["geometryGroupTriangles"], f"{name}: triangle cut and tier counts disagree")
        require(stats["shadowGeometrySelectedTriangles"] == sum(stats["shadowGeometrySelectedLodTriangles"]) +
                stats["shadowGeometryGroupTriangles"], f"{name}: shadow cut and tier counts disagree")
        if "geometryGroupLodTriangles" in stats:
            for prefix in ("geometry", "shadowGeometry"):
                require(sum(stats[prefix + "GroupLodTriangles"]) == stats[prefix + "GroupTriangles"] and
                        stats[prefix + "CandidateClusters"] + stats[prefix + "GroupCoveredClusters"] <=
                        stats[prefix + "InputClusters"], f"{name}: invalid group cut counters")
        captures[feedback_frame] = stats
    require(captures, f"{name}: no completed geometry feedback in the requested window")
    keys = ["geometryInputClusters", "geometryCandidateClusters", "geometrySelectedClusters", "geometrySelectedGroups",
            "geometrySelectedTriangles", "geometryGroupTriangles", "geometryFallbackClusters", "geometryWantedPages",
            "geometryAdmittedPages", "geometryResidentPages", "geometryFeedbackBytes"]
    result = {key: median([item[key] for item in captures.values()]) for key in keys}
    result["wantedDetailTriangles"] = median([sum(item["geometryWantedLodTriangles"][1:]) for item in captures.values()])
    result["selectedDetailTriangles"] = median([sum(item["geometrySelectedLodTriangles"][1:]) for item in captures.values()])
    result["geometryPageBudget"] = capacity
    result["completedCaptures"] = len(captures)
    result["firstCompletedView"] = min(captures)
    result["lastCompletedView"] = max(captures)
    result["peakSelectedTriangles"] = max(item["geometrySelectedTriangles"] for item in captures.values())
    result["peakCandidateClusters"] = max(item["geometryCandidateClusters"] for item in captures.values())
    result["peakWantedPages"] = max(item["geometryWantedPages"] for item in captures.values())
    result["coarseGroupCoveredClusters"] = median([
        item.get("geometryGroupCoveredClusters", MAX_GROUP_CLUSTERS * item["geometrySelectedGroups"])
        for item in captures.values()])
    result["maxGroupLevel"] = max([
        max((index + 1 for index, triangles in enumerate(item.get("geometryGroupLodTriangles", [item["geometryGroupTriangles"]]))
             if triangles), default=0) for item in captures.values()])
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--index", type=Path, action="append", required=True, help="staged mesh .antvindex")
    parser.add_argument("--min-source-triangles", type=int, required=True)
    parser.add_argument("--min-group-level", type=int, default=1)
    parser.add_argument("--min-far-group-level", type=int, default=1)
    parser.add_argument("--orthographic-width", type=int, action="append", default=[],
                        help="evaluate stored errors with the mesh's dominant extent projected to this many pixels")
    parser.add_argument("--pixel-error", type=float, default=1.4)
    parser.add_argument("--near", nargs=3, metavar=("TIMINGS", "FIRST", "LAST"))
    parser.add_argument("--far", nargs=3, metavar=("TIMINGS", "FIRST", "LAST"))
    parser.add_argument("--cropped", nargs=3, metavar=("TIMINGS", "FIRST", "LAST"))
    parser.add_argument("--over-pool", nargs=3, metavar=("TIMINGS", "FIRST", "LAST"))
    parser.add_argument("--away", nargs=3, metavar=("TIMINGS", "FIRST", "LAST"))
    parser.add_argument("--returned", nargs=3, metavar=("TIMINGS", "FIRST", "LAST"))
    args = parser.parse_args()
    try:
        require(all(width > 0 for width in args.orthographic_width) and math.isfinite(args.pixel_error) and
                args.pixel_error > 0, "orthographic widths and pixel error must be positive")
        assets = [inspect_index(path, args.orthographic_width, args.pixel_error) for path in args.index]
        total_triangles = sum(asset["sourceTriangles"] for asset in assets)
        require(total_triangles >= args.min_source_triangles, f"only {total_triangles} cooked source triangles")
        require(any(asset["groupLevels"] >= args.min_group_level for asset in assets),
                "the cooked assets do not reach the requested geometry group level")
        output = {"sourceTriangles": total_triangles, "assets": assets}
        for name in ("near", "far", "cropped", "over_pool", "away", "returned"):
            window = getattr(args, name)
            if window:
                output[name] = inspect_window(window, name)
        if "near" in output:
            near = output["near"]
            require(near["wantedDetailTriangles"] and near["selectedDetailTriangles"], "near: no requested and resident detail")
        if "far" in output:
            far = output["far"]
            require(far["geometrySelectedGroups"] > 0 and far["geometryGroupTriangles"] > 0,
                    "far: no actual group representation was selected")
            require(far["maxGroupLevel"] >= args.min_far_group_level, "far: selected cut missed the required group level")
            if "near" in output:
                require(far["geometrySelectedTriangles"] < near["geometrySelectedTriangles"],
                        "far: did not reduce the selected triangles compared to near")
        if "cropped" in output:
            crop = output["cropped"]
            require(0 < crop["geometryCandidateClusters"] < crop["geometryInputClusters"] -
                    crop["coarseGroupCoveredClusters"], "cropped: no measurable frustum rejection")
        if "over_pool" in output:
            pressure = output["over_pool"]
            require(pressure["geometryWantedPages"] > pressure["geometryAdmittedPages"] and
                    pressure["geometryFallbackClusters"] > 0 and pressure["geometrySelectedTriangles"] > 0,
                    "over-pool: no rendered fallback under measurable page pressure")
        if "away" in output:
            away = output["away"]
            require(away["completedCaptures"] > 1 and not any(away[key] for key in (
                "peakSelectedTriangles", "peakCandidateClusters", "peakWantedPages")),
                "away: the view did not publish new empty observations")
        if "returned" in output:
            returned = output["returned"]
            require(returned["geometrySelectedTriangles"] > 0 and returned["geometryWantedPages"] > 0,
                    "returned: visible geometry and its detail demand did not recover")
            if "away" in output and args.away[0] == args.returned[0]:
                require(returned["firstCompletedView"] > output["away"]["lastCompletedView"],
                        "returned: completed feedback did not advance beyond the empty view")
        print(json.dumps(output, indent=2))
    except (KeyError, OSError, TypeError, ValueError) as error:
        parser.exit(1, f"VG scale verification failed: {error}\n")


if __name__ == "__main__":
    main()
