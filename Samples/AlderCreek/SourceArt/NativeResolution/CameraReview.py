"""Same-camera native photo and motion checks, keeping lossless PNGs and only transient raw readbacks."""
import argparse
import os
from pathlib import Path
import shutil
import sys
from contextlib import contextmanager
from uuid import uuid4

import numpy as np

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from PrepareArt import digest, write_json
from VerifyTown import path_for, ppm
from SourceArt.NativeResolution.Capture import SIZES, VIEWS, capture
from SourceArt.NativeResolution.Compare import compare, read
from SourceArt.FoundryWalk.Continuity import inspect
from SourceArt.HighStreet.Detail import compare as compare_motion


@contextmanager
def readback_dir(work, prefix):
    # Inherit the workspace ACL. On Windows a private tempfile ACL can
    # exclude a second SID used by the restricted renderer.
    root = work.resolve(strict=True)
    path = root / (prefix + uuid4().hex)
    path.mkdir()
    try:
        yield path
    finally:
        if path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction()) or path.resolve(strict=True) != path:
            raise ValueError("Readback folder redirected")
        shutil.rmtree(path)


def distribution(folder, shot, height):
    receipt = read(folder/"receipt.json")
    total = receipt["submitted"]
    w,h,data = ppm(path_for(folder, receipt["shots"][shot]["frame"], total))
    if (w,h) != (SIZES[height], height):
        raise ValueError("Unexpected sensor dimensions")
    rgb = np.frombuffer(data, np.uint8).reshape(h, w, 3)
    y = rgb[:,:,0]*np.float32(.2126) + rgb[:,:,1]*np.float32(.7152) + rgb[:,:,2]*np.float32(.0722)
    # Measure the displayed code values, without equating contrast with fidelity.
    return dict(lumaPercentiles=np.percentile(y, [5,50,95]).tolist(), nearWhite=float((y>=250).mean()),
                nearBlack=float((y<=5).mean()), clippedChannel=float((rgb.max(axis=2)==255).mean()))


def ensure_run(stage, folder, height):
    t = read(folder/"timing.json")
    if (not t["success"] or t["droppedAdditiveRegionChanges"] or t["rhi"] != "d3d12"
            or any((t["mode"][k+"Width"], t["mode"][k+"Height"]) != (SIZES[height], height)
                   for k in ("requested","lastRender"))
            or not all(t["renderFeatures"][f] for f in ("gi", "vg", "vt", "vsm"))
            or any(f["virtualResources"]["streamFailedPages"] for f in t["renderFeatures"]["frames"])):
        raise ValueError(f"Incomplete native capture in {folder}")
    key = digest(stage/"Manifest.json")
    if (folder/"receipt.json").exists():
        r = read(folder/"receipt.json")
        if (r["manifest"] != key or r["exe"] != digest(stage/"AntRuntime.exe")
                or r["route"] != digest(folder/"camera.json") or list(r["shots"]) != VIEWS):
            raise ValueError("Different version or view set")
    elif read(folder/"continuity.json")["package"] != key:
        raise ValueError("Different motion asset set")


def photos(previous, stage, work, height, key, baseline):
    output = work/str(height)/key
    record = output/"comparison.json"
    old = baseline/"plates/new"/str(height)/key
    if not record.exists():
        with readback_dir(work, "capture-") as scratch:
            current = Path(scratch)/"view"
            capture(stage, current, height, "afternoon" if key=="day" else "blue-hour")
            ensure_run(previous, old, height)
            ensure_run(stage, current, height)
            report = compare(old, current)
            output.mkdir(parents=True, exist_ok=False)
            for name in VIEWS:
                entry = report["photos"][name]
                entry["display"] = [distribution(p,name,height) for p in (old,current)]
                if not all(np.isfinite(entry[k]) and entry[k] > 0 for k in ("edgeRatio","brightnessRatio")):
                    raise ValueError("Invalid display metric")
                shutil.copyfile(current/(name+".png"), output/(name+".png"))
            for item in ("camera.json","receipt.json","game.log","timing.json"):
                shutil.copyfile(current/item,output/item)
            write_json(record,report)
    ensure_run(previous,old,height)
    ensure_run(stage,output,height)
    result = read(record)
    for folder,key in ((old,"before"),(output,"after")):
        r=read(folder/"receipt.json")
        if (result[key]!=r["manifest"] or result["route"]!=r["route"]
                or result["resolution"]!=r["resolution"] or list(result["photos"])!=VIEWS
                or any(digest(folder/(name+".png"))!=r["shots"][name]["image"] for name in VIEWS)):
            raise ValueError(f"Changed review images in {folder}")
    return result


def motion(previous, stage, work, height, baseline):
    output = work/str(height)/"motion"
    old=baseline/"movement"/str(height)/"new"
    ensure_run(previous, old, height)
    with readback_dir(work, "travel-") as scratch:
        current=Path(scratch)/"view"
        inspect(stage, current, height)
        ensure_run(stage, current, height)
        output.mkdir(parents=True, exist_ok=False)
        compare_motion(old, current, output/"comparison.json")
        for name in ("timing.json","continuity.json"):
            shutil.copyfile(current/name,output/name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, required=True, help="Prior revision directory with native reference buffers")
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--heights", nargs="+", type=int, choices=SIZES, default=[2160,1440,1080])
    parser.add_argument("--modes", nargs="+", choices=["motion","day","blue"], default=["motion","day","blue"])
    args=parser.parse_args()
    if any(v for k,v in os.environ.items() if k.startswith(("ANT_RENDER_", "ANT_D3D12_"))):
        raise ValueError("Clear renderer overrides before testing")
    stage=args.stage.resolve(strict=True)
    baseline=args.baseline.resolve(strict=True)
    previous=baseline/"delivery/PortableStage"
    if digest(stage/"Game/rendering.json")!=digest(previous/"Game/rendering.json"):
        raise ValueError("Not the same rendering settings")
    work=args.work.resolve()
    work.mkdir(exist_ok=True,parents=True)
    for height in args.heights:
        for key in args.modes:
            if key=="motion":
                motion(previous,stage,work,height,baseline)
            else:
                photos(previous,stage,work,height,key,baseline)
            print("Checked",height,key,flush=True)
