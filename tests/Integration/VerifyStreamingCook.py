"""End-to-end two-region cook, source invalidation, lazy reads and scene retirement."""

import argparse
import copy
from concurrent.futures import ThreadPoolExecutor
from OwnedTestWorkspace import test_workspace
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import uuid


def dump(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def uid(key):
    return str(uuid.uuid5(uuid.NAMESPACE_URL, "ant://stream-fixture/" + key))


def run(command, marker, expected=True):
    done = subprocess.run(list(map(str, command)), capture_output=True, timeout=180)
    log = (done.stdout + done.stderr).decode("utf-8", errors="replace")
    if (done.returncode == 0) != expected:
        raise RuntimeError(log[-6000:])
    rows = [line[len(marker) :] for line in log.splitlines() if line.startswith(marker)]
    if not rows:
        raise RuntimeError("Missing process receipt\n" + log[-2000:])
    return json.loads(rows[-1])


def fill(project):
    content = project / "Content"
    folder = content / "Archive"
    folder.mkdir()
    scene = json.loads((content / "Scenes/Gallery.antscene").read_text(encoding="utf-8-sig"))
    proto = next(
        a for a in scene["Actors"] if any(p["Value"] == "Display plinth" for p in a["Properties"])
    )
    scene.update(Actors=[], ComponentOrder=[], PrefabInstances=[], SceneId=uid("scene"))
    for index in range(495):
        stem = f"Record{index:04}"
        tex = f"{stem}Tex"
        mat = f"{stem}Mat"
        for name, kind in ((tex, "Texture"), (mat, "Material")):
            dump(
                folder / (name + ".antmeta"),
                {"FileVersion": 1, "Id": uid(name), "Type": kind, "Tags": {}, "Dependencies": []},
            )
        (folder / (tex + ".anttex")).write_text(
            "ANTTEX 1\nWidth = 1\nHeight = 1\nFormat = R8G8B8A8Unorm\nPixelsRGBA8 = 191,148,94,255\n",
            encoding="utf-8",
        )
        (folder / (mat + ".antmat")).write_text(
            'AntMaterial 2\nDebugName = "Archive"\nBaseColor = Color(1, 1, 1, 1)\n'
            + f"AlbedoTexture = AssetRef(Id={uid(tex)}, Path=asset://Game/Archive/{tex}.anttex, Type=Texture)\n"
            + "NormalTexture = None\nOrmTexture = None\nMetallic = 0\nRoughness = 0.6\nNormalScale = 1\nEmissive = Color(0, 0, 0, 1)\n",
            encoding="utf-8",
        )
        actor = copy.deepcopy(proto)
        actor["Id"], actor["RootComponent"], actor["Label"] = uid(stem), uid(stem + "/root"), stem
        for prop in actor["Properties"]:
            if prop["Name"] == "DebugLabel":
                prop["Value"] = stem
        comp = actor["Components"][0]
        comp["Id"] = actor["RootComponent"]
        comp["Owner"] = actor["Id"]
        for prop in comp["Properties"]:
            if prop["Name"] == "Material":
                prop["Value"] = f"asset://Game/Archive/{mat}.antmat"
        scene["Actors"].append(actor)
        scene["ComponentOrder"].append(comp["Id"])
    dump(content / "Scenes/Archive.antscene", scene)
    dump(
        project / "Gallery.antcook",
        {"Version": 1, "DeferredScenes": ["asset://Game/Scenes/Archive.antscene"]},
    )
    return folder / "Record0000Tex.anttex"


def stage_files(root):
    return {
        path.relative_to(root).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
        for path in root.rglob("*")
        if path.is_file()
    }


def verify_patch(cook, base, target, clean, work, label):
    patch = work / (label + "-patch")
    applied = work / (label + "-applied")
    marker = "AntCookResult "
    created = run([cook, f"--patch-base={base}", f"--patch-target={target}", f"--patch={patch}"], marker)
    materialized = run([cook, f"--patch-base={base}", f"--apply-patch={patch}", f"--stage={applied}"], marker)
    expected = stage_files(clean)
    assert stage_files(target) == stage_files(applied) == expected
    old = stage_files(base)
    changed = {path: digest for path, digest in expected.items() if old.get(path) != digest}
    assert stage_files(patch / "Files") == changed
    assert created == materialized and set(created["changedFiles"]) == set(changed)
    assert created["patchPayloadBytes"] == sum((patch / "Files" / name).stat().st_size for name in changed)
    rejected = work / (label + "-rejected")
    failure = run([cook, f"--patch-base={target}", f"--apply-patch={patch}", f"--stage={rejected}"], marker, False)
    assert "does not match the base" in failure["error"] and not rejected.exists()
    return created


def author_additive(args, work):
    project = work / "AdditiveAuthor"
    shutil.copytree(args.gallery, project, ignore=shutil.ignore_patterns("Saved"))
    scenes = project / "Content/Scenes"
    base = json.loads((scenes / "Gallery.antscene").read_text(encoding="utf-8-sig"))
    proto = next(actor for actor in base["Actors"] if actor["Label"] == "Crate" and len(actor["Components"]) == 2)

    def add_heightfield(actor, name):
        folder = project / "Content/Collision"
        folder.mkdir(exist_ok=True)
        (folder / (name + ".antheight")).write_bytes(
            b"ANTHEIGHT 1\n" + struct.pack("<II6d4HB", 2, 2, 0, 6, 0.125, 2, 2, 1, 0, 0, 0, 0, 0)
        )
        dump(folder / (name + ".antmeta"),
             {"FileVersion": 1, "Id": uid(name), "Type": "Heightfield", "Tags": {}, "Dependencies": []})
        component = uid(name + "/collider")
        actor["Components"].append({
            "Id": component, "Type": "HeightfieldColliderComponent", "Owner": actor["Id"],
            "Parent": actor["RootComponent"], "SiblingOrder": 0,
            "Properties": [
                {"Name": "Active", "Type": "Bool", "Value": True},
                {"Name": "RelativeTransform", "Type": "Transform",
                 "Value": {"Matrix": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]}},
                {"Name": "Heightfield", "Type": "AssetReference",
                 "Value": f"AssetRef(Id={uid(name)}, Path=asset://Game/Collision/{name}.antheight, Type=Heightfield)"},
            ],
        })
        return component

    layout = []
    for index, label in enumerate(("RegionA", "RegionB", "RegionC")):
        actor = copy.deepcopy(proto)
        actor["Id"], actor["Label"] = uid(label), label
        for prop in actor["Properties"]:
            if prop["Name"] == "DebugLabel":
                prop["Value"] = label
        replacements = {component["Id"]: uid(f"{label}/{n}") for n, component in enumerate(actor["Components"])}
        actor["RootComponent"] = replacements[actor["RootComponent"]]
        for component in actor["Components"]:
            component["Id"] = replacements[component["Id"]]
            component["Owner"] = actor["Id"]
        if label == "RegionB":
            add_heightfield(actor, "RegionGround")
        regional = copy.deepcopy(base)
        regional.update(SceneId=uid(f"scene/{label}"), Actors=[actor],
                        ComponentOrder=[component["Id"] for component in actor["Components"]], PrefabInstances=[])
        dump(scenes / (label + ".antscene"), regional)
        layout.append({"Scene": f"asset://Game/Scenes/{label}.antscene", "Origin": [index * 40, 0, 0],
                       "LoadRadius": 30, "UnloadRadius": 37})
    base_actor = next(actor for actor in base["Actors"]
                      if any(prop["Value"] == "Display plinth" for prop in actor["Properties"]))
    base["ComponentOrder"].append(add_heightfield(base_actor, "BaseGround"))
    dump(scenes / "Gallery.antscene", base)
    (project / "Config").mkdir()
    dump(project / "Config/regions.json", {"Version": 1, "Regions": layout})
    dump(project / "Gallery.antcook", {"Version": 1, "DeferredScenes": [region["Scene"] for region in layout],
         "Files": [{"Source": "Config/regions.json", "Path": "Game/regions.json"}]})
    return project, base


def verify_additive(args, work):
    project, _ = author_additive(args, work)
    stage = work / "additive-stage"
    run([args.cook, f"--project={project / 'Gallery.antproject'}", f"--stage={stage}", f"--cache={work / 'cache'}"],
        "AntCookResult ")
    fixture = run([args.probe, stage, "--additive"], "AntAdditiveProbe ")
    assert fixture["peakActive"] == 2 and fixture["cancellations"] >= 1 and fixture["failures"] == 0
    assert fixture["regionalHeightfieldReleased"]
    exe = stage / "AntRuntime.exe"
    route = work / "region-route.json"
    dump(route, {"Version": 1, "Keys": [
        {"Frame": 1, "Position": [20, 0, 0], "Rotation": [0, 0, 0, 1]},
        {"Frame": 601, "Position": [20, 0, 0], "Rotation": [0, 0, 0, 1]},
        {"Frame": 602, "Position": [60, 0, 0], "Rotation": [0, 1, 0, 0]},
        {"Frame": 603, "Position": [0, 0, 0], "Rotation": [0, 0, 0, 1]},
    ]})
    timings = work / "additive-timings.json"
    frame = run([exe, "--rhi=null", "--frames=603", f"--region-route={route}", "--wait-regions", f"--timings={timings}"],
                "AntRuntimeResult ")
    assert frame["additiveRegions"]["peakActive"] == 2 and len(frame["additiveRegions"]["active"]) == 1
    trace = json.loads(timings.read_text())
    changes = trace["additiveRegionChanges"]
    assert [change["frame"] for change in changes] == [1, 602, 603] and trace["droppedAdditiveRegionChanges"] == 0
    for change in changes:
        sample = change["presented"]
        assert sample["frame"] == change["frame"] and sample["scene"]
        assert sample["cpuToSubmitMs"] >= sample["streamPumpMs"] >= 0 and sample["sceneSyncMs"] >= 0
        assert sample["gpuMs"] is None
    events = trace["assetStreamEvents"]
    assert trace["assetStreamEventStorageBytes"] > 0
    assert any(event["stage"] == "decode" and event["thread"] > 0 for event in events)
    assert any(event["stage"] == "publish" and event["thread"] == 0 for event in events)
    manifest = json.loads((stage / "Manifest.json").read_text())
    file = stage / next(asset["File"]["Path"] for asset in manifest["Assets"] if asset["LogicalPath"].endswith("RegionC.antscene"))
    file.write_bytes(file.read_bytes() + b"damaged")
    failure = run([args.probe, stage, "--additive-damaged"], "AntAdditiveProbe ")
    assert failure["failures"] == 1 and failure["peakActive"] == 2

    layout_path = project / "Config/regions.json"
    offset_layout = json.loads(layout_path.read_text(encoding="utf-8"))
    offset_layout["Regions"][2]["StreamingCenter"] = [142, 20, 38]
    dump(layout_path, offset_layout)
    offset_stage = work / "offset-center-stage"
    run([args.cook, f"--project={project / 'Gallery.antproject'}", f"--stage={offset_stage}", f"--cache={work / 'cache'}"],
        "AntCookResult ")
    offset = run([args.probe, offset_stage, "--additive-offset-center"], "AntOffsetCenterProbe ")
    assert offset == {"coldReads": 1, "originPreserved": True, "hysteresis": True}
    return {"normal": fixture, "damagedNeighbor": failure, "runtime": frame["additiveRegions"], "offsetCenter": offset}


def main():
    parser = argparse.ArgumentParser()
    for name in ("cook", "probe", "gallery", "evidence"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    args.evidence.mkdir(parents=True, exist_ok=True)
    with test_workspace(args.evidence, "stream-") as work:
        project = work / "Author"
        shutil.copytree(args.gallery, project, ignore=shutil.ignore_patterns("Saved"))
        target = fill(project)

        def cook(name, cache="cache", previous=None):
            stage = work / name
            compare = [f"--previous-report={previous}"] if previous else []
            report = run(
                [
                    args.cook,
                    "--project=" + str(project / "Gallery.antproject"),
                    "--stage=" + str(stage),
                    "--cache=" + str(work / cache),
                    *compare,
                ],
                "AntCookResult ",
            )
            return stage, report

        cold, first = cook("cold")
        warm, repeat = cook("repeat")
        assert first["derivedBuilds"] == 1000 and first["assetFilesPublished"] == 1000
        assert repeat["derivedBuilds"] == 0 and repeat["cacheHits"] == 1000
        assert (cold / "Manifest.json").read_bytes() == (warm / "Manifest.json").read_bytes()
        record = next((work / "cache").glob("*.asset"))
        damaged = bytearray(record.read_bytes())
        damaged[0] ^= 1
        record.write_bytes(damaged)
        healed, repair = cook("repaired")
        assert repair["derivedBuilds"] == 1 and repair["cacheHits"] == 999
        assert (healed / "Manifest.json").read_bytes() == (warm / "Manifest.json").read_bytes()
        target.write_text(target.read_text().replace("191,148", "90,148"), encoding="utf-8")
        with ThreadPoolExecutor(max_workers=2) as workers:
            revisions = [workers.submit(cook, name, "cache", work / "cold.cook.json") for name in ("revised", "concurrent")]
            concurrent = [job.result() for job in revisions]
        assert sum(report["derivedBuilds"] for _, report in concurrent) == 1
        revised, delta = max(concurrent, key=lambda item: item[1]["derivedBuilds"])
        assert delta["derivedBuilds"] == 1 and delta["cacheHits"] == 999
        clean, clean_receipt = cook("clean-revised", "fresh-cache")
        assert clean_receipt["derivedBuilds"] == 1000
        patch = verify_patch(args.cook, cold, revised, clean, work, "texture")
        assert len(patch["changedFiles"]) == 3
        assert {"Manifest.json", "Runtime.antproject"} <= set(patch["changedFiles"])
        changes = json.loads((work / (revised.name + ".cook.json")).read_text())["Changes"]
        assert list(changes["Assets"].values()) == [["Sha256", "DerivationKey"]]
        stream = run([args.probe, revised], "AntStreamProbe ")
        manifest = json.loads((revised / "Manifest.json").read_text())
        asset = next(
            x for x in manifest["Assets"] if x["LogicalPath"].endswith("Record0000Tex.anttex")
        )
        published = revised / asset["File"]["Path"]
        published.write_bytes(published.read_bytes() + b"damaged")
        exe = revised / manifest["Executable"]["Path"]
        normal = run([exe, "--rhi=null", "--frames=3"], "AntRuntimeResult ")
        assert normal["success"] and normal["actors"] == 7
        refusal = run([args.probe, revised, "--reject-broken-region"], "AntStreamRejection ")
        assert refusal["originalSceneStillPlaying"] and refusal["residentAssets"] == 9
        invalid = run([exe, "--validate-only"], "AntRuntimeResult ", False)
        assert not invalid["success"] and "hash mismatch" in invalid["error"]
        evidence = {
            "records": 1000,
            "coldBuilds": 1000,
            "warmBuilds": 0,
            "modifiedBuilds": 1,
            "corruptedCacheRebuilds": repair["derivedBuilds"],
            "failedRegion": refusal,
            "warmMaterializedFiles": repeat["assetFilesPublished"],
            "stream": stream,
            "startupWithDamagedOptional": normal["success"],
            "wholePackageCheck": invalid["error"],
            "texturePatch": patch,
            "additive": verify_additive(args, work),
        }
        dump(args.evidence / "summary.json", evidence)
        print(json.dumps(evidence))


if __name__ == "__main__":
    main()
