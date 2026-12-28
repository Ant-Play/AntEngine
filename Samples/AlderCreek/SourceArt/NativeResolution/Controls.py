"""Separate read-only depth and light-grid decisions from page streaming changes."""
import argparse
import json
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, write_json
from SourceArt.NativeResolution.Capture import capture
from SourceArt.NativeResolution.Compare import compare

DEPTH = "ANT_RENDER_MASK_LEQUAL"
LIGHTS = "ANT_RENDER_DISABLE_LOCAL_LIGHT_GRID"
VIEWS = ["pot", "inside", "market", "cinema", "blades", "parked"]


def read(path):
    return json.loads(path.read_bytes())


def record(stage, folder, flag, isolated, verify):
    views, hold = (["cinema"], 320) if isolated else (VIEWS, 128)
    if not verify:
        try:
            if flag:
                os.environ[flag] = "1"
            capture(stage, folder, 1440, "blue-hour", views, hold)
        finally:
            if flag:
                os.environ.pop(flag, None)
    rec = read(folder/"receipt.json")
    t = read(folder/"timing.json")
    if (rec["manifest"] != digest(stage/"Manifest.json") or rec["exe"] != digest(stage/"AntRuntime.exe")
            or rec["preset"] != "blue-hour" or rec["resolution"] != [2560, 1440]
            or rec["route"] != digest(folder/"camera.json") or list(rec["shots"]) != views
            or rec["submitted"] != hold * len(views) or not t["success"] or t["droppedAdditiveRegionChanges"]):
        raise ValueError(f"Different player or camera sequence at {folder}")
    row = t["renderFeatures"]["frames"][rec["shots"]["cinema"]["frame"]-1]
    resources = row["virtualResources"]
    info = {k:resources[k] for k in ("textureResidentPages", "textureMissingPages",
                                    "geometrySelectedTriangles", "geometryFallbackClusters")}
    info.update(direct=row["localLights"]["directSubmitted"], gi=row["gi"]["localLightCount"])
    if info["direct"] != info["gi"] or resources["streamFailedPages"]:
        raise ValueError("Mismatched lights or failed page requests")
    return info


def check(stage, work, verify):
    if DEPTH in os.environ or LIGHTS in os.environ:
        raise ValueError("Remove existing depth or light-grid overrides")
    exe = digest(stage/"AntRuntime.exe")
    shader = digest(stage/"Shaders/AntBuiltin.ashlib")
    report = dict(manifest=digest(stage/"Manifest.json"), exe=exe, shader=shader, cases={}, cinema={})
    controls = work/"controls"
    for label, flag in (("normal", None), ("depth", DEPTH), ("lights", LIGHTS)):
        location = controls/label
        report["cinema"][label] = record(stage, location, flag, False, verify)
        if flag:
            report["cases"][label] = dict(control=flag, **compare(controls/"normal", location))
    isolated = dict(player=exe, shaders=shader, frames=320, stats={})
    single = work/"lights"
    for label, flag in (("default", None), ("depth", DEPTH), ("all", LIGHTS)):
        location = single/label
        stats = record(stage, location, flag, True, verify)
        if flag:
            stats.update(compare(single/"default", location)["photos"]["cinema"])
        isolated["stats"][label] = stats
    write_json(work/"checked/controls.json", report)
    write_json(work/"checked/lamps.json", isolated)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--verify-only", action="store_true", help="Revalidate an existing capture set without rendering")
    args = parser.parse_args()
    check(args.stage.resolve(strict=True), args.work.resolve(), args.verify_only)
