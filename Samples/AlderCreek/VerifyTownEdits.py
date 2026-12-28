"""Recook an edited storefront and resident with stable source IDs in a private copy of the town."""

import argparse
import json
from pathlib import Path
import shutil
from types import SimpleNamespace
import uuid

from BuildTown import tools_in, json_output
from PrepareArt import digest, environment, run, write_json
from VerifyTown import capture, contrast, inspect_cameras
from TownRoutes import VIEWPOINTS


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def object_named(scene, label):
    return next(a for a in scene["Actors"] if a["Label"] == label)


def product(source, name, suffix, kind):
    matches = [a for a in read(source / "imports" / (name + ".json"))["Assets"]
             if a["Type"] == kind and a["Key"].endswith(suffix)]
    if len(matches) != 1:
        raise RuntimeError(f"Expected one {name}/{suffix}, found {len(matches)}")
    return matches[0]


def compare_edited_views(work, original_stage, edited_stage):
    names = ("diner", "nora")
    cameras = dict(VIEWPOINTS, diner=((14.47, -3.30, 2.32), (14, -.38, 3.0)))
    route, frames = inspect_cameras(work, names, 48, original_stage, cameras)
    options = SimpleNamespace(work=work, resolution="1280x800")
    before = capture("before", original_stage, options, route, frames, [])
    after = capture("after", edited_stage, options, route, frames, [], verify_activity=False)
    differences = {}
    for name in names:
        result = contrast(work / "before" / before["shots"][name]["ppm"], work / "after" / after["shots"][name]["ppm"])
        if result["channelsDifferentOver2"] <= 0:
            raise RuntimeError("No visible edit at " + name)
        differences[name] = result
    return differences


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--town", type=Path, required=True, help="BuildTown working directory")
    parser.add_argument("--tools", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--capture", action="store_true")
    args = parser.parse_args()
    town = args.town.resolve()
    work = args.work.resolve() / ("town-edit-" + uuid.uuid4().hex[:10])
    work.mkdir(parents=True)
    env = environment(work)
    project = work / "Project" / "AlderCreek.antproject"
    location = town / "location.json"
    source = Path(read(location)["project"]).parent if location.exists() else town / "Project"
    shutil.copytree(source, project.parent, ignore=shutil.ignore_patterns("SourceArt", "Saved", "Intermediate", "bin", "obj", "__pycache__"))
    scenes = project.parent / "Content/Scenes"
    startup = scenes / "Startup.antscene"
    diner = scenes / "DinerInterior.antscene"
    old = {p.name: digest(p) for p in (startup, diner)}
    exterior = object_named(read(startup), "Redbird exterior")
    letter = product(town, "Redbird", "redbird.name", "StaticMesh")
    ink = product(town, "Redbird", "cherry.piping", "Material")
    sign = next(c for c in exterior["Components"] if c["Type"] == "StaticMeshComponent" and
              any(p["Name"] == "StaticMesh" and (letter["Id"] in str(p["Value"]) or
                  letter["AssetPath"] in str(p["Value"])) for p in c["Properties"]))
    nora = object_named(read(diner), "Nora")
    binding = next(c for c in nora["Components"] if "alder.resident" in json.dumps(c))
    evidence = {"originalHashes": old, "signMesh": letter["Id"], "paint": ink["Id"], "resident": nora["Id"], "binding": binding["Id"]}

    def edit(label, scene, ops):
        commands = work / (label + ".json")
        write_json(commands, {"version": 1, "commands": [{"op": "open", "path": "asset://Game/Scenes/" + scene.name},
                   *ops, {"op": "undo"}, {"op": "redo"}, {"op": "save"}]})
        log = work / (label + ".log")
        run([tools_in(args.tools, "AntEditor"), "--project", project, "--scene-commands", commands], log, work, env)
        if not json_output(log)["ok"]:
            raise ValueError(label + " edit failed")
    edit("sign", startup, [{"op": "set-property", "target": sign["Id"], "name": "Material", "value": ink["AssetPath"]}])
    edit("resident", diner, [{"op": "set-managed-field", "target": binding["Id"], "field": "heading", "value": -68.0},
                           {"op": "set-managed-field", "target": binding["Id"], "field": "phase", "value": 1.8},
                           {"op": "set-managed-field", "target": binding["Id"], "field": "greeting", "value": "The pie just came out of the oven."}])
    new = {p.name: digest(p) for p in (startup, diner)}
    if any(old[name] == new[name] for name in old):
        raise RuntimeError("An editor change did not persist")
    for path in (startup, diner):
        original = source / "Content/Scenes" / path.name
        if digest(original) != old[path.name] or read(original)["SceneId"] != read(path)["SceneId"]:
            raise RuntimeError("Source scene identity or original working tree changed")
    if ink["Id"] not in startup.read_text(encoding="utf-8-sig") and ink["AssetPath"] not in startup.read_text(encoding="utf-8-sig"):
        raise RuntimeError("Edited storefront lost its material reference")
    if "The pie just came out of the oven." not in diner.read_text(encoding="utf-8-sig"):
        raise RuntimeError("Edited greeting not serialized")
    stage = work / "EditedStage"
    cmd = [tools_in(args.tools, "AntCook"), "--project=" + str(project), "--stage=" + str(stage),
         "--cache=" + str(town / "CookCache"), "--report=" + str(work / "edited-cook.json")]
    prior = town / "Stage.cook.json"
    if prior.is_file():
        cmd.append("--previous-report=" + str(prior))
    run(cmd, work / "cook.log", work, env)
    run([stage / "AntRuntime.exe", "--validate-only"], work / "validate.log", work, env)
    evidence.update(editedHashes=new, stageManifestSHA256=digest(stage / "Manifest.json"), stage=str(stage))
    active = read(town / "Stage/Manifest.json")
    edited = read(stage / "Manifest.json")
    def indexed(manifest):
        return {a["Id"]:a["File"]["Sha256"] for a in manifest["Assets"]}
    old_index, new_index = indexed(active), indexed(edited)
    changed = sorted(i for i in old_index.keys() | new_index.keys() if old_index.get(i) != new_index.get(i))
    wanted = sorted(read(path)["SceneId"] for path in (startup,diner))
    if changed != wanted:
        raise RuntimeError(f"Expected two edited scene payloads, found {changed}")
    evidence["changedCookedSceneIds"] = changed
    if args.capture:
        evidence["visual"] = compare_edited_views(work, town / "Stage", stage)
    write_json(work / "verification.json", evidence)
    print(work / "verification.json")


if __name__ == "__main__":
    main()
