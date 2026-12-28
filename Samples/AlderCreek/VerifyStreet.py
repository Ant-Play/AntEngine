"""Check the authored street survey, then walk into the new fixtures in a packaged game."""

import argparse
from collections import Counter
import gzip
import hashlib
import json
import math
from pathlib import Path
import struct
from types import SimpleNamespace

import numpy as np

from PrepareArt import PUBLISHED, SAMPLE, digest, write_json
from StreetPaving import surfaces
from TownLayout import ant, market_lights, AWNING_LAMPS
from TownTerrain import source_triangles
from VerifyTerrain import checkpoint_start, execute, waypoint


MARKET = "Market Row and valley approaches"


def check_tyres():
    """Check exported vertices against the actual crown, independent of the Blender placement code."""
    records = json.loads((PUBLISHED / "manifest.json").read_bytes())["Assets"]

    def payload(group):
        record = records[group]
        with gzip.open(PUBLISHED / record["archive"], "rb") as source:
            data = source.read()
        if hashlib.sha256(data).hexdigest() != record["glbSHA256"]:
            raise ValueError(f"{group} exchange checksum mismatch")
        return data

    def road_mesh(name):
        # Sample the actual exported surface, including the aggregate and cracks.
        raw = payload(name)
        size = struct.unpack_from("<I", raw, 12)[0]
        gltf = json.loads(raw[20:20+size])
        prim = gltf["meshes"][0]["primitives"][0]

        def read(index, columns):
            a = gltf["accessors"][index]
            v = gltf["bufferViews"][a["bufferView"]]
            dtype = np.dtype({5126: "<f4",5125:"<u4",5123:"<u2"}[a["componentType"]])
            offset = 28+size+v.get("byteOffset",0)+a.get("byteOffset",0)
            return np.ndarray((a["count"],columns),dtype,raw,offset,
                              strides=(v.get("byteStride",columns*dtype.itemsize),dtype.itemsize))

        p = read(prim["attributes"]["POSITION"],3)
        x,y = np.unique(-p[:,2]),np.unique(p[:,0])
        ix,iy = np.searchsorted(x,-p[:,2]),np.searchsorted(y,p[:,0])
        z = np.full((len(x),len(y)),np.nan)
        z[ix,iy] = p[:,1]
        if not np.isfinite(z).all() or z.size!=len(p):
            raise ValueError(f"{name}: missing or duplicate grid samples")
        faces=read(prim["indices"],1).reshape(-1,3)
        # Every authored cell has the diagonal connecting its two equal-coordinate corners.
        lo=ix[faces].min(axis=1)*len(y)+iy[faces].min(axis=1)
        corners=(ix*len(y)+iy)[faces]
        if not (np.any(corners==lo[:,None],axis=1) & np.any(corners==(lo+len(y)+1)[:,None],axis=1)).all():
            raise ValueError(f"{name}: unexpected tessellation")
        return x,y,z

    tiles = [(name,m) for key,name,m in surfaces() if key.startswith("road-")]
    grids = {name:road_mesh(name) for name in sorted({t[0] for t in tiles})}

    def separation(x, y, z):
        for name,m in tiles:
            a,b,depth=grids[name]
            u,v=(x-m[12])/m[0],(y-m[13])/m[5]
            if not (a[0]<=u<=a[-1] and b[0]<=v<=b[-1]):
                continue
            # Invert the road bank, then compare in the panel's local normal direction.
            du,dz=x-m[12],z-m[14]
            u=(du*m[0]+dz*m[2])/(m[0]*m[0]+m[2]*m[2])
            u=min(max(u,a[0]),a[-1])
            i,j=max(0,int(a.searchsorted(u))-1),max(0,int(b.searchsorted(v))-1)
            tx,ty=(u-a[i])/(a[i+1]-a[i]),(v-b[j])/(b[j+1]-b[j])
            third=depth[i+1,j] if tx>ty else depth[i,j+1]
            h=depth[i,j]*(1-max(tx,ty))+depth[i+1,j+1]*min(tx,ty)+third*abs(tx-ty)
            return float(du*m[8]+dz*m[10]-h)
        raise ValueError("Vehicle outside the paved roadway")

    street = payload("MainStreet")
    contact_ceiling = max(m[14] for _,m in tiles)+.008
    result = {}
    for car in ("pear", "delivery", "butter", "harbor", "merlot"):
        source = SimpleNamespace(group="MainStreet", node="street.auto." + car)
        positions, _ = source_triangles(street, source)
        center = [(min(axis) + max(axis)) * 0.5 for axis in zip(*positions)]
        # The lowest vertices in the four quadrants should each form a tread
        # contact patch. The compressed tread and protruding aggregate both contribute.
        clearances = {}
        for x, y, z in positions:
            # Mirrors and brightwork may overhang the kerb above the road.
            if z > contact_ceiling:
                continue
            key = (x > center[0], y > center[1])
            clearances[key] = min(separation(x, y, z), clearances.get(key, math.inf))
        if len(clearances) != 4 or any(abs(v) > .002 for v in clearances.values()):
            raise ValueError(f"Tyre contact failed for {car}: {clearances}")
        result[car] = [round(1000 * clearances[k], 4) for k in sorted(clearances)]
    return result


def check_layout():
    scene = json.loads((SAMPLE / "Content/Scenes/Startup.antscene").read_bytes())
    (market,) = (actor for actor in scene["Actors"] if actor["Label"] == MARKET)
    survey = SAMPLE / "SourceArt/Districts/MainStreet.route.json"
    boxes = json.loads(survey.read_bytes())["boxes"]
    lighting = list(market_lights())
    colliders, lamps = [], []
    for component in market["Components"]:
        properties = {p["Name"]: p["Value"] for p in component["Properties"]}
        if component["Type"] == "BoxColliderComponent":
            colliders.append((*properties["Center"], *properties["HalfExtents"]))
        if component["Type"] in ("PointLightComponent", "SpotLightComponent"):
            matrix = properties["RelativeTransform"]["Matrix"]
            position = matrix[12:15]
            shaded = position[1] in AWNING_LAMPS and position[0] == -.5
            if shaded != (component["Type"] == "SpotLightComponent"):
                raise ValueError(f"Incorrect awning fixture at {position}")
            if shaded and (matrix[:3] != [0, 0, -1] or abs(properties["SourceRadius"] - .132) > 1e-6):
                raise ValueError(f"Misaligned shade or emitter at {position}")
            lamps.append((*position, *properties["Color"][:3], properties["Intensity"], properties["Range"]))

    def inventory(rows):
        # The editor serializes colors as float32, positions as doubles.
        return Counter(tuple(round(value, 5) for value in row) for row in rows)

    if inventory(colliders) != inventory(
        (*ant(center), *(v * 0.5 for v in ant(size))) for center, size in boxes
    ):
        raise ValueError("Startup colliders differ from the Main Street survey")
    if inventory(lamps) != inventory(
        (*ant(pos), *color, power, radius) for pos, color, power, radius in lighting
    ):
        raise ValueError("Startup lights differ from TownLayout.market_lights")
    return {"surveySHA256": digest(survey), "colliders": len(colliders), "lamps": len(lamps)}


def check_blocker(stage, directory, gameplay, start, target, plane):
    directory.mkdir(parents=True, exist_ok=True)
    route = directory / "route.json"
    write_json(
        route,
        {
            "Version": 1,
            "Waypoints": [
                waypoint("Stand clear of the fixture", start, Checkpoint="restore"),
                waypoint("Walk into its front face", target, TimeoutSeconds=3),
            ],
        },
    )
    code, walk = execute(stage, directory, route, checkpoint_start(start), gameplay, False)
    stop = walk["waypoints"][-1]
    # These approaches head north (+X in Ant). The capsule stops one radius short.
    if (
        code == 0
        or walk["complete"]
        or walk["completed"] != 1
        or not stop["grounded"]
        or not stop["lastBlocker"].startswith(MARKET + " (")
        or not math.isclose(stop["feet"][0], plane - gameplay["radius"], abs_tol=0.035)
        or not math.isclose(stop["feet"][1], start[1], abs_tol=0.035)
    ):
        raise RuntimeError(f"Unexpected contact at {directory.name}: {stop}")
    return {"feet": stop["feet"], "blocker": stop["lastBlocker"], "grounded": stop["grounded"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    stage, work = args.stage.resolve(strict=True), args.work.resolve()
    gameplay = json.loads((stage / "Game/gameplay.json").read_bytes())["scenes"][0]
    report = {"manifestSHA256": digest(stage / "Manifest.json"), "layout": check_layout(), "contacts": {}}
    report["wheelClearanceMm"] = check_tyres()
    for label, start, target, plane in [
        ("parked-car", [-6.45, 0.44, -0.111], [-4.08, 0.44, -0.111], -5.0),
        ("fruit-stand", [-1.53, 3.418, 0.021], [-0.32, 3.418, 0.021], -0.633),
        ("bakery", [-1.52, 1.44, 0.021], [0.65, 1.44, 0.021], 0.0),
    ]:
        report["contacts"][label] = check_blocker(stage, work / label, gameplay, start, target, plane)
        print(f"{label} verified", flush=True)
    write_json(work / "receipt.json", report)


if __name__ == "__main__":
    main()
