"""Reconcile Blender source IDs, cooked cluster topology and live scene placements."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import struct

from PrepareArt import SAMPLE, digest, write_json
from StreetPaving import surfaces


def read(path):
    return json.loads(path.read_bytes())


def geometry(stage, asset):
    """Count each cluster's finest level exactly once. Never sum LODs or group alternatives."""
    virtual = asset["Virtual"]
    path = stage / virtual["Index"]["Path"]
    if digest(path) != virtual["Index"]["Sha256"]:
        raise ValueError(f"Index hash mismatch for {path}")
    raw = path.read_bytes()
    if raw[:12] not in (b"ANTVIRTUAL1\n",b"ANTVIRTUAL2\n",b"ANTVIRTUAL3\n"):
        raise ValueError(f"Unsupported VG directory {path}")
    page_count = struct.unpack_from("<I",raw,12)[0]
    cursor = 16+page_count*36
    count = struct.unpack_from("<I",raw,cursor)[0]
    cursor+=4
    low = high = 0
    for _ in range(count):
        levels=struct.unpack_from("<I",raw,cursor+28)[0]
        if not 1<=levels<=4:
            raise ValueError(f"Bad cluster at {cursor}")
        cursor+=32
        low+=struct.unpack_from("<I",raw,cursor+8)[0]//3
        cursor+=levels*16
        high+=struct.unpack_from("<I",raw,cursor-8)[0]//3
    groups=struct.unpack_from("<I",raw,cursor)[0] if cursor<len(raw) else 0
    return {"full":high, "resident":low,"clusters":count,"groups":groups,"pages":page_count,
            "payloadBytes":(stage/virtual["Pages"]["Path"]).stat().st_size}


def verify(stage):
    source = SAMPLE/"SourceArt"
    inventory = read(source/"AssetInventory.json")
    masters = {name for _,name,_ in surfaces()}
    index = read(stage/"Manifest.json")
    assets = {a["LogicalPath"]:a for a in index["Assets"]}
    counts=Counter()
    by_scene=defaultdict(Counter)
    placements=Counter()
    for a in index["Assets"]:
        if a["Type"]!="Scene":
            continue
        path=stage/a["File"]["Path"]
        if digest(path)!=a["File"]["Sha256"]:
            raise ValueError(f"Scene identity mismatch at {path}")
        for actor in read(path)["Actors"]:
            for c in actor["Components"]:
                if c["Type"]!="StaticMeshComponent":
                    continue
                props={p["Name"]:p["Value"] for p in c["Properties"]}
                mesh=props.get("StaticMesh")
                if not mesh or not props["Active"]:
                    continue
                counts[mesh]+=1
                by_scene[a["LogicalPath"]][mesh]+=1
                group=mesh.split("/")[4]
                if group in masters:
                    placements[(group,tuple(round(x,6) for x in props["RelativeTransform"]["Matrix"]))]+=1
    expected=Counter((name,tuple(round(x,6) for x in mat)) for _,name,mat in surfaces())
    if expected!=placements or any(value!=1 for value in placements.values()):
        raise ValueError(f"Missing or overlapping surface patches: {expected-placements}, {placements-expected}")
    sources={}
    for group,art in inventory.items():
        ids = {row["Key"]: row["File"] for row in read(source/"IdentitySeeds"/(group+".json"))["Assets"]}
        for node in art["meshNodes"]:
            key="mesh:"+node["antId"]
            if key in ids:
                sources[f"asset://Game/Imported/{group}/"+ids[key]]=node
    if missing:=set(counts)-set(sources):
        raise ValueError(f"Unknown meshes: {sorted(missing)[:3]}")
    unique=expanded=vg=0
    focus={}
    for path,n in counts.items():
        item=assets[path]
        master=sources[path]
        full=master["triangles"]
        unique+=full
        expanded+=n*full
        is_new=path.split("/")[4] in masters or master["antId"].startswith("street.auto.") and ".plate." not in master["antId"]
        if "Virtual" in item:
            geom=geometry(stage,item)
            if geom["full"]!=full:
                raise ValueError(f"Cluster detail count {geom['full']} differs from {full} in {path}")
            vg+=n*full
            if is_new:
                focus[master["antId"]]={"instances":n,**geom}
        elif is_new:
            raise ValueError(f"No VG pages for {path}")
    textures=[p for p,a in assets.items() if a["Type"]=="Texture" and "Virtual" in a]
    for name in masters:
        if sum(f"/Imported/{name}/" in p for p in textures)!=3:
            raise ValueError(f"{name} must supply three virtual maps")
    return {"stage":digest(stage/"Manifest.json"),"sourceLibraryTriangles":sum(v["triangles"] for v in inventory.values()),
            "usedUniqueTriangles":unique,"placedTriangles":expanded,"placedVirtualTriangles":vg,
            "uniqueMeshes":len(counts),"placements":sum(counts.values()),"virtualTextures":len(textures),
            "placedByScene":{s:sum(sources[key]["triangles"]*n for key,n in c.items()) for s,c in by_scene.items()},
            "newVirtualAssets":focus}


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage",type=Path,required=True)
    parser.add_argument("--report",type=Path,required=True)
    args=parser.parse_args()
    result=verify(args.stage.resolve())
    write_json(args.report,result)
    print(result["usedUniqueTriangles"],"unique source triangles,",result["placedTriangles"],"placed across the map")
