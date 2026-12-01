"""End-to-end two-region cook, source invalidation, lazy reads and scene retirement."""

import argparse
import copy
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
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


def main():
    parser = argparse.ArgumentParser()
    for name in ("cook", "probe", "gallery", "evidence"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    args.evidence.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="stream-", dir=args.evidence) as sub:
        work = Path(sub)
        project = work / "Author"
        shutil.copytree(args.gallery, project, ignore=shutil.ignore_patterns("Saved"))
        target = fill(project)

        def cook(name):
            stage = work / name
            report = run(
                [
                    args.cook,
                    "--project=" + str(project / "Gallery.antproject"),
                    "--stage=" + str(stage),
                    "--cache=" + str(work / "cache"),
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
        revised, delta = cook("revised")
        assert delta["derivedBuilds"] == 1 and delta["cacheHits"] == 999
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
        }
        dump(args.evidence / "summary.json", evidence)
        print(json.dumps(evidence))


if __name__ == "__main__":
    main()
