"""Exercise native material authoring and the staged material parent closure."""

import argparse
import json
import hashlib
from pathlib import Path
import shutil
import subprocess
import struct
from OwnedTestWorkspace import test_workspace


def run(args, marker, success=True):
    result = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
    combined = (result.stdout + result.stderr).decode(errors="replace")
    if (result.returncode == 0) != success:
        raise RuntimeError(combined)
    rows = [line[len(marker):] for line in combined.splitlines() if line.startswith(marker)]
    if not rows:
        raise RuntimeError("no result receipt\n" + combined)
    return json.loads(rows[-1])


def verify(args, root):
    project = root / "Project"
    shutil.copytree(args.sample, project)
    descriptor = project / "Sample.antproject"
    content = project / "Content"
    parent_id = "22222222-3333-4444-5555-666666666666"
    child_id = "ad0d7391-0678-4f5b-b4ab-66cc171faa22"
    parent_uri = "asset://Game/Materials/Checker.antmat"
    child_uri = "asset://Game/Materials/Finish.antmat"
    file = content / "Materials/Finish.antmat"
    file.write_text(
        f"AntMaterial 4\nParent = {parent_uri}\nOverride.Roughness = 0.25\n",
        encoding="utf-8",
    )
    file.with_suffix(".antmeta").write_text(
        json.dumps({"FileVersion": 1, "Id": child_id, "Type": "Material"}), encoding="utf-8"
    )
    scene = content / "Scenes/Startup.antscene"
    original_scene = scene.read_text(encoding="utf-8-sig")
    assert parent_id in original_scene and parent_uri in original_scene
    scene.write_text(original_scene.replace(parent_id, child_id).replace(parent_uri, child_uri), encoding="utf-8")
    cli = [args.editor, "--material-instance", f"--project={descriptor}", f"--asset={child_uri}"]
    fingerprint = run(cli + ["--name=DoubleSided", "--value=true"], "AntMaterialInstanceResult ")["fingerprint"]
    run(
        cli + ["--name=DoubleSided", "--clear", "--expected-fingerprint=stale"],
        "AntMaterialInstanceResult ",
        success=False,
    )
    assert "Override.DoubleSided = true" in file.read_text(encoding="utf-8")
    run(
        cli + ["--name=DoubleSided", "--clear", f"--expected-fingerprint={fingerprint}"],
        "AntMaterialInstanceResult ",
    )
    assert "Override.DoubleSided" not in file.read_text(encoding="utf-8")
    assert "Override.Roughness = 0.25" in file.read_text(encoding="utf-8")

    texture = content / "Textures/Checker.anttex"
    texture.write_bytes(b"ANTTEX 2\n" + struct.pack("<IIIII", 1, 1, 128, 128, 512) +
                        bytes((140, 70, 40, 255)) * (128 * 128))
    mesh = content / "Meshes/Triangle.antmesh"
    for native, flag in ((texture, "VirtualTexture"), (mesh, "VirtualGeometry")):
        meta = native.with_suffix(".antmeta")
        document = json.loads(meta.read_text(encoding="utf-8"))
        document.setdefault("Tags", {})[flag] = "true"
        meta.write_text(json.dumps(document), encoding="utf-8")

    stage = root / "Stage"
    cook = [args.cook, f"--project={descriptor}", f"--runtime={args.runtime}"]
    run(cook + [f"--stage={stage}"], "AntCookResult ")
    manifest = json.loads((stage / "Manifest.json").read_text(encoding="utf-8"))
    index = {asset["Id"].lower(): asset for asset in manifest["Assets"]}
    child = index[child_id]
    assert child["File"]["Version"] == 4 and child["Dependencies"] == [index[parent_id]["Id"]]
    cooked = (stage / child["File"]["Path"]).read_text(encoding="utf-8")
    assert "Override.Roughness = 0.25" in cooked and f"Parent = {parent_uri}" in cooked
    run([stage / args.runtime.name, "--validate-only", "--rhi=null"], "AntRuntimeResult ")

    reference = root / "Reference"
    run(cook + [f"--stage={reference}", "--full-resident"], "AntCookResult ")
    reference_manifest = json.loads((reference / "Manifest.json").read_text(encoding="utf-8"))
    reference_index = {asset["Id"].lower(): asset for asset in reference_manifest["Assets"]}
    assert index.keys() == reference_index.keys()
    paged_provenance = json.loads((root / "Stage.cook.json").read_text(encoding="utf-8"))
    full_provenance = json.loads((root / "Reference.cook.json").read_text(encoding="utf-8"))
    assert paged_provenance["RenderAssetMode"] == "use-asset-tags"
    assert full_provenance["RenderAssetMode"] == "full-resident"
    paged_derive = {item["Id"].lower(): item for item in paged_provenance["Assets"]}
    reference_derive = {item["Id"].lower(): item for item in full_provenance["Assets"]}
    for native in (texture, mesh):
        asset = next(item for item in index.values() if item["LogicalPath"].endswith("/" + native.name))
        key = asset["Id"].lower()
        assert "Virtual" in asset and "Virtual" not in reference_index[key]
        assert paged_derive[key]["DerivationKey"] != reference_derive[key]["DerivationKey"]
        assert paged_derive[key]["RenderAssetDerivation"] == "virtual-pages"
        assert reference_derive[key]["RenderAssetDerivation"] == "full-resident"
        assert (reference / reference_index[key]["File"]["Path"]).read_bytes() == native.read_bytes()
        for part in ("Index", "Pages"):
            payload = asset["Virtual"][part]
            assert hashlib.sha256((stage / payload["Path"]).read_bytes()).hexdigest() == payload["Sha256"]
    run([reference / args.runtime.name, "--validate-only", "--rhi=null"], "AntRuntimeResult ")

    # Both the material reader and the staged manifest must accept the authored coat layer.
    parent_file = content / "Materials/Checker.antmat"
    header, body = parent_file.read_text(encoding="utf-8").split("\n", 1)
    assert header == "AntMaterial 1"
    parent_file.write_text("AntMaterial 6\n" + body.rstrip() +
                           "\nClearcoatFactor = 0.5\nClearcoatRoughness = 0.28\n", encoding="utf-8")
    file.write_text(f"AntMaterial 7\nParent = {parent_uri}\nOverride.ClearcoatFactor = 0\n", encoding="utf-8")
    coated = root / "Clearcoat"
    run(cook + [f"--stage={coated}"], "AntCookResult ")
    versions = {a["Id"].lower(): a["File"]["Version"] for a in json.loads((coated / "Manifest.json").read_bytes())["Assets"]}
    assert versions[parent_id] == 6 and versions[child_id] == 7
    run([coated / args.runtime.name, "--validate-only", "--rhi=null"], "AntRuntimeResult ")

    (content / "Materials/Checker.antmat").write_text(
        f"AntMaterial 4\nParent = {child_uri}\n", encoding="utf-8"
    )
    failed = root / "Cyclic"
    run(cook + [f"--stage={failed}"], "AntCookResult ", success=False)
    assert not failed.exists(), "cycle published a stage"


def main():
    parser = argparse.ArgumentParser()
    for field in ("editor", "cook", "runtime", "sample", "scratch"):
        parser.add_argument(f"--{field}", required=True, type=Path)
    args = parser.parse_args()
    args.scratch.mkdir(parents=True, exist_ok=True)
    with test_workspace(args.scratch, "MaterialInstance-") as scratch:
        verify(args, scratch)


if __name__ == "__main__":
    main()
