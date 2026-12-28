"""Check published authoring sources and the runtime's real texture dependencies."""
import argparse
import json
from pathlib import Path
import sys

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from PrepareArt import digest, write_json
from TownTerrain import materialize
from VerifyDensity import verify as verify_density

MATERIALS = {
    "MainStreet": ["Sierra spruce bough", "Forest bark"],
    "Hillside": ["Sierra spruce bough", "Alder street branch leaf spray"],
    "PublicRealm": ["Alder street branch leaf spray", "Foothill vegetation and dry grass"],
}


def read(path):
    return json.loads(path.read_bytes())


def check(stage, resident=False):
    source = SAMPLE / "SourceArt"
    library = read(source / "Published/manifest.json")["Assets"]
    inventory = read(source / "AssetInventory.json")
    manifest = read(stage / "Manifest.json")
    assets = {entry["Id"]: entry for entry in manifest["Assets"]}
    summary = {"manifest": digest(stage / "Manifest.json"), "source": {}, "materials": {}}
    shader = manifest["ShaderArtifact"]
    if digest(stage / shader["Path"]) != shader["Sha256"]:
        raise ValueError("shader artifact mismatch")
    summary["shader"] = shader["Sha256"]
    for name, materials in MATERIALS.items():
        data = library[name]
        if digest(SAMPLE / data["blend"]) != data["blendSHA256"]:
            raise ValueError(f"edited source {name} has not been published")
        if digest(source / "Published" / data["archive"]) != data["archiveSHA256"]:
            raise ValueError(f"invalid published exchange file for {name}")
        imported = SAMPLE / "Content/Imported" / name
        package = read(imported / "import.antimport.json")
        if not any(dep["SHA256"] == data["glbSHA256"] == inventory[name]["glbSHA256"]
                   for dep in package["InputDependencies"] if dep["File"].lower().endswith(".glb")):
            raise ValueError(f"native import disagrees with Blender export for {name}")
        seeds = {a["Key"]: (a["Id"], a["File"]) for a in read(source / "IdentitySeeds" / (name + ".json"))["Assets"]}
        if any(seeds.get(a["Key"]) != (a["Id"], a["File"]) for a in package["Assets"]):
            raise ValueError(f"unstable identities in {name}")
        summary["source"][name] = dict(triangles=inventory[name]["triangles"], nativeAssets=len(package["Assets"]),
                                       sourceSHA256=data["blendSHA256"], glbSHA256=data["glbSHA256"])
        for material in materials:
            [record] = [a for a in package["Assets"] if a["DisplayName"] == material and a["Type"] == "Material"]
            cooked = assets[record["Id"]]
            props = dict(line.split(" = ", 1) for line in (imported / record["File"]).read_text(encoding="utf-8-sig").splitlines()
                         if " = " in line)
            dependencies = cooked["Dependencies"]
            if len(set(dependencies)) != 3 or any(assets[k]["Type"] != "Texture" for k in dependencies):
                raise ValueError(f"incomplete surface maps for {name}/{material}")
            for role in ("AlbedoTexture", "NormalTexture", "OrmTexture"):
                if not any(k in props[role] for k in dependencies):
                    raise ValueError(f"missing cooked {role} for {name}/{material}")
            if material.endswith(("spray", "bough")):
                if (props["AlphaMode"] != "MASK" or props["DoubleSided"] != "true" or
                        not 0 < float(props["AlphaCutoff"]) < 1 or not 0 < float(props["DiffuseWrap"]) <= 1):
                    raise ValueError(f"invalid leaf controls for {name}/{material}")
            density = inventory[name]["materials"][material]["albedoTexelsPerMeter"]
            virtual = [k for k in dependencies if "Virtual" in assets[k]]
            if material == "Foothill vegetation and dry grass":
                if density < 100 or len(virtual) != (0 if resident else 3):
                    raise ValueError("invalid foothill surface scale or residency")
            summary["materials"][name + "/" + material] = dict(id=record["Id"], textureIds=dependencies,
                                                                virtualMaps=len(virtual), texelsPerMeter=density)
    _, terrain = materialize(SAMPLE / "Content", verify=True)
    summary["terrain"] = terrain
    if not resident:
        summary["geometry"] = verify_density(stage)
    return summary


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage", type=Path, required=True)
    p.add_argument("--report", type=Path, required=True)
    p.add_argument("--resident", action="store_true")
    args = p.parse_args()
    report = check(args.stage.resolve(), args.resident)
    write_json(args.report, report)
    print(f"verified {len(report['materials'])} materials, terrain geometry and {report['manifest']}")
