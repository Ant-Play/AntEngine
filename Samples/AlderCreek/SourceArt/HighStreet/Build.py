"""Apply the R26 ground pass to the two original R25 collections in a G-drive work folder."""
from pathlib import Path
import hashlib
import json
import sys
import bpy
from mathutils import Vector

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ART = HERE.parent
sys.path[:0] = [str(HERE), str(ART)] + [str(ART / folder) for folder in (
    "Districts", "Foundry", "SodaWorks", "Foxtail", "StreetStudy", "Promenade")]
from PromenadeKit import Kit
from Streets import street
from Windrows import windrows


class GroundKit(Kit):
    def __init__(self, collection):
        self.objects = {o["antId"]: o for o in collection.all_objects if o.type == "MESH"}
        self.stats = {}

    def finish(self, key, part, replace=False):
        obj = self.objects[key]
        if obj.get("antHighStreet"):
            raise ValueError(f"Expected an unmodified R25 input at {key}")
        before = obj.get("antPromenade")
        super().finish(key, part, replace)
        if before is None:
            del obj["antPromenade"]
        obj["antHighStreet"] = True


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def build(root, name, apply):
    src = root / "input" / (name + ".blend")
    record = json.loads((root / "input/manifest.json").read_bytes())["Assets"][name]
    dst = root / "Project" / record["blend"]
    if dst.resolve() == src or digest(src) != record["blendSHA256"]:
        raise ValueError("Source mismatch")
    dst.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.open_mainfile(filepath=str(src), load_ui=False, use_scripts=False)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = "NONE"
    collection = bpy.data.collections["Export"]
    kit = GroundKit(collection)
    transforms = {key: obj.matrix_world.copy() for key, obj in kit.objects.items()}
    details = apply(kit)
    if {o["antId"] for o in collection.all_objects if o.type == "MESH"} != set(transforms):
        raise ValueError("Mesh membership changed")
    for key in kit.stats:
        obj = kit.objects[key]
        if obj.matrix_world != transforms[key] or obj.data.validate(verbose=True):
            raise ValueError(f"Invalid transform, topology or UV on {key}")
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(dst), compress=True, relative_remap=False)
    proof = dict(source=digest(src), output=digest(dst), objects=kit.stats, details=details)
    (root / (name + "-author.json")).write_text(json.dumps(proof, indent=2), encoding="utf-8")
    print(name, kit.stats, details, flush=True)


if __name__ == "__main__":
    work = Path(sys.argv[sys.argv.index("--") + 1]).resolve(strict=True)
    build(work, "PublicRealm", street)
    build(work, "Canopy", windrows)
