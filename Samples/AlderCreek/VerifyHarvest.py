"""Audit the installed street, the character slots and the streamed district inventories."""

import argparse
from collections import Counter
import json
from pathlib import Path

from PrepareArt import SAMPLE, digest, write_json
from TownLayout import (
    ant,
    lane_lights,
    porch_lights,
    booth_lights,
    lobby_lights,
    aisle_lights,
    market_lights,
    shop_lights, AWNING_LAMPS, south_fixtures,
    cedar_stems,
)
from VerifyDensity import verify as measure_geometry

REGIONS = {"street": "Startup", "cafe": "DinerInterior", "cinema": "CinemaQuarter", "garden": "CedarHeights"}
RESIDENTS = {"Nora": "DinerInterior", "June": "CinemaQuarter", "Tess": "CinemaQuarter"}
LIGHTS = {
    "Main Street, plaza and delivery lane": lambda: [*lane_lights(), *shop_lights(), *(light for light, _, _ in south_fixtures())],
    "Market Row and valley approaches": market_lights,
    "Marquee lamps and Redbird aisle pendants": aisle_lights,
    "Redbird counter and dining room": booth_lights,
    "Orpheum ticket lobby": lobby_lights,
    "Cedar Heights and the rooftop overlook": porch_lights,
}


def read(path):
    return json.loads(path.read_bytes())


def packed(*values):
    return tuple(round(float(x), 5) for x in values)


def audit(stage):
    stage = stage.resolve(strict=True)
    art = SAMPLE / "SourceArt"
    inventory = read(art / "AssetInventory.json")
    sources = read(art / "Published/manifest.json")["Assets"]
    assets = {a["LogicalPath"]: a for a in read(stage / "Manifest.json")["Assets"]}
    inventory_by_path = {}
    counts = Counter()
    expected = Counter()
    seen_lights = set()
    crate_boxes = Counter()
    loaded_lights = Counter()
    for group in ("Harvest", "Hillside", "ShopGoods", "FountainGoods", "Canopy", *RESIDENTS):
        source = inventory[group]
        record = sources[group]
        if source["glbSHA256"] != record["glbSHA256"]:
            raise ValueError(f"Outdated source inventory for {group}")
        if group in RESIDENTS:
            if (
                len(source["skins"]) != 1
                or source["skins"][0]["joints"] != (63 if group == "Nora" else 62)
                or set(source["clips"]) != {"Idle", "WalkInPlace", "Talk", {"Nora":"ServeTray","June":"FramePhotograph","Tess":"Welcome"}[group]}
                or len(source["meshNodes"]) != 1
            ):
                raise ValueError(f"{group} must be one character with facial and dialogue controls and all four clips")
        if group == "Hillside":
            continue
        seeds = {a["Key"]: a for a in read(art / "IdentitySeeds" / (group + ".json"))["Assets"]}
        for node in source["meshNodes"]:
            key = node["antId"]
            row = seeds["mesh:" + key]
            path = "asset://Game/Imported/" + group + "/" + row["File"]
            item = assets[path]
            if row["Id"] != item["Id"] or item["Type"] != "StaticMesh":
                raise ValueError(f"Changed identity for {path}")
            if group in RESIDENTS:
                area = RESIDENTS[group]
            elif group == "Harvest":
                area = REGIONS[key.split(".")[1]]
            elif group == "FountainGoods":
                area = "DinerInterior"
            else:
                area = "CedarHeights" if key.startswith("silver.garden.") else "Startup"
            inventory_by_path[path] = (area, key)
            expected[area, key] += 1
    for logical, asset in assets.items():
        if asset["Type"] != "Scene":
            continue
        area = Path(logical).stem
        source = stage / asset["File"]["Path"]
        if digest(source) != asset["File"]["Sha256"]:
            raise ValueError(f"Changed stage scene {source}")
        doc = read(source)
        if Counter(doc["ComponentOrder"]) != Counter(c["Id"] for a in doc["Actors"] for c in a["Components"]):
            raise ValueError(f"Broken component order in {area}")
        for owner in doc["Actors"]:
            name = owner["Label"]
            lights = Counter()
            for component in owner["Components"]:
                props = {p["Name"]: p["Value"] for p in component["Properties"]}
                if not props.get("Active", True):
                    continue
                kind = component["Type"]
                if kind == "StaticMeshComponent":
                    path = props.get("StaticMesh")
                    if path in inventory_by_path:
                        target, key = inventory_by_path[path]
                        if target != area or component["Owner"] != owner["Id"]:
                            raise ValueError(f"Unexpected region or owner for {key} in {area}")
                        counts[area, key] += 1
                if kind in ("PointLightComponent", "SpotLightComponent"):
                    matrix = props["RelativeTransform"]["Matrix"]
                    pendant = (
                        name == "Redbird counter and dining room"
                        or name == "Marquee lamps and Redbird aisle pendants"
                        or (name == "Main Street, plaza and delivery lane" and
                            (abs(matrix[12] - 1.97) < 0.0001 or matrix[12] < -11.8))
                        or (name == "Market Row and valley approaches" and
                            matrix[13] in AWNING_LAMPS and matrix[12] == -.5)
                    )
                    if "SourceRadius" in props and not 0.0 <= props["SourceRadius"] <= .5:
                        raise ValueError(f"Out-of-range practical radius on {name}")
                    if pendant != (kind == "SpotLightComponent"):
                        raise ValueError(f"Incorrect fixture type on {name}")
                    if pendant and (
                        packed(*matrix[:3]) != packed(0, 0, -1)
                        or (props["InnerConeAngle"], props["OuterConeAngle"]) != (52, 86)
                    ):
                        raise ValueError(f"Misaligned pendant on {name}")
                    loaded_lights[area] += 1
                    pos = props["RelativeTransform"]["Matrix"][12:15]
                    lights[packed(*pos, *props["Color"][:3], props["Intensity"], props["Range"])] += 1
                if kind == "BoxColliderComponent" and name == "Main Street, plaza and delivery lane":
                    crate_boxes[packed(*props["Center"], *props["HalfExtents"])] += 1
            if name in LIGHTS:
                fixtures = Counter(packed(*ant(x), *c, w, r) for x, c, w, r in LIGHTS[name]())
                if fixtures != lights:
                    raise ValueError(f"Light position, color or attenuation differs on {name}")
                seen_lights.add(name)
    if counts != expected or set(counts.values()) != {1} or set(LIGHTS) != seen_lights:
        raise ValueError(f"Missing or duplicated assemblies {expected - counts}, {counts - expected}")
    boxes = read(art / "Districts/Harvest.route.json")["boxes"]
    stems = list(cedar_stems())
    for pos, size in [*boxes, *stems]:
        if crate_boxes[packed(*ant(pos), *(v * 0.5 for v in ant(size)))] != 1:
            raise ValueError(f"Missing street collision at {pos}")
    textures = [
        a
        for p, a in assets.items()
        if p.startswith("asset://Game/Imported/Hillside/") and a["Type"] == "Texture" and "Virtual" in a
    ]
    if len(textures) < 6:
        raise ValueError("The lawn and paving both require virtual color, normal and surface maps")
    return {
        "density": measure_geometry(stage),
        "fixtureMeshesByScene": dict(Counter(area for area, key in counts if key.startswith("harvest."))),
        "lightsByScene": dict(loaded_lights),
        "crateColliders": len(boxes),
        "trunkColliders": len(stems),
        "studyMeshesByScene": dict(Counter(area for area, key in counts if key.startswith("silver."))),
        "hillsideVirtualMaps": len(textures),
        "characters": {
            name: {k: inventory[name][k] for k in ("clips", "skins", "triangles", "glbSHA256")}
            for name in RESIDENTS
        },
    }


def audit_trace(path, stage):
    """Use sampled GPU feedback for residency. Exclude topology rebuilds from pose-only traffic."""
    log = read(path)
    if (
        not log["success"]
        or log["rhi"] != "d3d12"
        or Path(log["manifest"]).resolve() != (stage / "Manifest.json").resolve()
    ):
        raise ValueError(f"Require a successful D3D12 trace from the supplied stage at {path}")
    features = log["renderFeatures"]
    rows = features["frames"]
    if not rows or not all(features[name] for name in ("vg", "vt", "vsm", "gi")):
        raise ValueError("Missing live VG, VT, VSM or GI frame data")
    for row in rows:
        lights = row["localLights"]
        if (
            row["virtualResources"]["streamFailedPages"]
            or lights["directSubmitted"] != lights["activeAuthored"] + lights["activeOptions"]
            or lights["directSubmitted"] != row["gi"]["localLightCount"]
        ):
            raise ValueError(f"Page failure or incomplete direct and indirect lighting in frame {row['frame']}")
    poses = [r["gi"] for r in rows if r["gi"]["dynamicRefitPrimitives"] and not r["gi"]["dynamicTopologyBuilds"]]
    feedback = [r["virtualResources"] for r in rows if r["virtualResources"]["feedbackFrame"]]
    if not feedback:
        raise ValueError("No completed page feedback")
    return {
        "traceSHA256": digest(path),
        "adapter": log["adapter"],
        "samples": len(rows),
        "activeLights": sorted({r["localLights"]["directSubmitted"] for r in rows}),
        "feedbackSamples": len(feedback),
        "peakSelectedVGTriangles": max(v["geometrySelectedTriangles"] for v in feedback),
        "peakResidentVGPages": max(v["geometryResidentPages"] for v in feedback),
        "peakResidentVTPages": max(v["textureResidentPages"] for v in feedback),
        "peakReusedShadowPages": max(r["vsm"]["reusedPages"] for r in rows),
        "peakRenderedShadowPages": max(r["vsm"]["renderedPages"] for r in rows),
        "peakSecondaryProbes": max(r["gi"]["secondaryPublishedProbes"] for r in rows),
        "poseUpdateSamples": len(poses),
        "peakPoseUploadBytes": max((gi["movingGeometryUploadBytes"] for gi in poses), default=0),
        "peakMovingTraceTriangles": max(r["gi"]["movingTracedTriangles"] for r in rows),
        "peakPoseAge": max(r["gi"]["dynamicMaxPoseAge"] for r in rows),
        "streamFailedPages": 0,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--trace", type=Path, action="append", help="Check a matching AntRuntime --timings file")
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    report = audit(args.stage)
    if args.trace:
        report["traces"] = [audit_trace(path, args.stage) for path in args.trace]
    write_json(args.report, report)
    print(json.dumps({k: v for k, v in report.items() if k != "density"}))
