"""Export editable Blender collections through the ordinary Ant bridge, with reusable GLB receipts."""

import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import subprocess
import shutil
import tempfile
import uuid


SAMPLE = Path(__file__).resolve().parent
REPO = SAMPLE.parents[1]
BRIDGE = REPO / "programs/AntImport/Blender/ExportToAnt.py"
PUBLISHED = SAMPLE / "SourceArt/Published"


def environment(work):
    result = os.environ.copy()
    for key, folder in {
        "TEMP": "tmp", "TMP": "tmp", "TMPDIR": "tmp", "LOCALAPPDATA": "local", "APPDATA": "roaming",
        "BLENDER_USER_RESOURCES": "blender", "BLENDER_USER_CONFIG": "blender/config", "BLENDER_USER_CACHE": "blender/cache",
        "XDG_CACHE_HOME": "cache", "CUDA_CACHE_PATH": "cache/cuda", "DOTNET_CLI_HOME": "dotnet",
        "NUGET_PACKAGES": "nuget/packages", "NUGET_HTTP_CACHE_PATH": "nuget/http"
    }.items():
        path = work / "scratch" / folder
        path.mkdir(parents=True, exist_ok=True)
        result[key] = str(path)
    result.update(PYTHONDONTWRITEBYTECODE="1", DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_ADD_GLOBAL_TOOLS_TO_PATH="0",
                  DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE="1", DOTNET_GENERATE_ASPNET_CERTIFICATE="false",
                  MSBUILDDISABLENODEREUSE="1")
    return result


def digest(path):
    # Player command normalization also accepts path-like arguments.
    with Path(path).open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def hidden_process():
    """Prevent a test helper or child console from becoming a foreground application."""
    if os.name != "nt":
        return {}
    return {"startupinfo": subprocess.STARTUPINFO(dwFlags=subprocess.STARTF_USESHOWWINDOW, wShowWindow=0),
            "creationflags": subprocess.CREATE_NO_WINDOW}


def background_player(command):
    """Keep the window and real swap chain, but never show it or capture raw mouse input."""
    args = [str(v) for v in command]
    if not args or Path(args[0]).name.lower() != "antruntime.exe" or "--validate-only" in args:
        return args
    if not any(v.startswith("--frames=") for v in args):
        if not any(v.startswith("--walk-route=") for v in args):
            raise ValueError("A background player needs a bounded route or frame count")
        # The route exits when completed. This is a watchdog for broken automation.
        args.append("--frames=300000")
    if "--render-hidden" not in args:
        args.append("--render-hidden")
    return args


def run(command, log, cwd, env):
    log.parent.mkdir(parents=True, exist_ok=True)
    with log.open("wb") as out:
        result = subprocess.run(background_player(command), cwd=cwd, env=env, stdout=out,
                                stderr=subprocess.STDOUT, **hidden_process())
    if result.returncode:
        tail = log.read_bytes()[-1600:].decode("utf-8", errors="replace")
        raise RuntimeError(f"{log.name} failed ({result.returncode})\n{tail}")


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    pending = path.with_name("." + path.name + "-" + uuid.uuid4().hex + ".tmp")
    try:
        pending.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        os.replace(pending, path)
    finally:
        pending.unlink(missing_ok=True)


ASSETS = {
    "Orpheum": "Architecture", "Redbird": "Architecture", "Printworks": "Architecture", "StreetLamp": "Architecture", "EntryDoor": "Architecture",
    "GuestBook": "Architecture", "OrpheumRelief": "Architecture", "OrpheumCrest": "Architecture",
    "Hillside": "Districts", "PublicRealm": "Districts", "StreetNeighbours": "Districts",
    "MainStreet": "Districts", "Dressing": "Architecture", "Harvest": "Districts",
    "Macadam": "Districts", "ChipSeal": "Districts", "RoadMend": "Districts",
    "Terrazzo": "Districts", "BroomFinish": "Districts", "SierraFired": "Districts",
    "Nora": "People", "June": "People", "Tess": "People",
    "Foundry": "Districts", "Jean": "People", "Iris": "People",
    "Receiving": "Receiving",
    "Nursery": "Nursery",
    "FountainGoods": "Architecture", "ShopGoods": "Districts", "Canopy": "Districts",
}


def restore_published(record, target):
    archive = PUBLISHED / record["archive"]
    if archive.parent != PUBLISHED or digest(archive) != record["archiveSHA256"]:
        raise ValueError("Published Blender archive checksum mismatch for " + target.name)
    fd, name = tempfile.mkstemp(dir=target.parent, prefix=".restore-", suffix=".glb")
    pending = Path(name)
    try:
        with os.fdopen(fd, "wb") as output, gzip.open(archive, "rb") as source:
            shutil.copyfileobj(source, output)
        if digest(pending) != record["glbSHA256"]:
            raise ValueError("Published glTF payload checksum mismatch for " + target.name)
        os.replace(pending, target)
    finally:
        pending.unlink(missing_ok=True)


def publish_validated(work, project, names=None):
    PUBLISHED.mkdir(parents=True, exist_ok=True)
    manifest = PUBLISHED / "manifest.json"
    records = json.loads(manifest.read_bytes())["Assets"] if names is not None and manifest.exists() else {}
    selected = ASSETS if names is None else names
    for name in selected:
        kind = ASSETS[name]
        glb = work / "glb" / (name + ".glb")
        receipt = json.loads(glb.with_suffix(".json").read_text(encoding="utf8"))
        group = json.loads((project.parent / "Content/Imported" / name / "import.antimport.json").read_text(encoding="utf-8-sig"))
        glb_hash = digest(glb)
        if not any(d["File"].lower().endswith(".glb") and d["SHA256"] == glb_hash for d in group["InputDependencies"]):
            raise ValueError(f"{name}: native publication does not match the GLB")
        blend = SAMPLE / "SourceArt" / kind / (name + ".blend")
        if digest(blend) != receipt["SourceSHA256"] or glb_hash != receipt["GLBSHA256"]:
            raise ValueError(f"{name}: source changed after Blender export")
        archive = PUBLISHED / (name + "-" + glb_hash[:16] + ".glb.gz")
        if not archive.is_file():
            fd, temporary = tempfile.mkstemp(dir=PUBLISHED, prefix=".publish-")
            pending = Path(temporary)
            try:
                with os.fdopen(fd, "wb") as dest, glb.open("rb") as source:
                    with gzip.GzipFile(fileobj=dest, filename="", mode="wb", compresslevel=6, mtime=0) as compressed:
                        shutil.copyfileobj(source, compressed)
                with gzip.open(pending, "rb") as check:
                    if hashlib.file_digest(check, "sha256").hexdigest() != glb_hash:
                        raise ValueError("Compressed source verification failed")
                os.replace(pending, archive)
            finally:
                pending.unlink(missing_ok=True)
        items = []
        for asset in group["Assets"]:
            identity = {key: asset[key] for key in ("Key", "Id", "Type", "File")}
            if not asset["Persistent"]:
                identity["Fingerprint"] = asset["Fingerprint"]
            items.append(identity)
        seed = SAMPLE / "SourceArt/IdentitySeeds" / (name + ".json")
        if seed.is_file():
            # An artist may bring a named material or mesh back in a later revision.
            # Keep its ID reserved without publishing an asset that is absent from this exchange.
            keys = {item["Key"] for item in items}
            ids = {item["Id"] for item in items}
            paths = {item["File"].casefold() for item in items}
            previous = json.loads(seed.read_text(encoding="utf-8-sig"))["Assets"]
            items.extend(item for item in previous if "Fingerprint" not in item and item["Key"] not in keys
                         and item["Id"] not in ids and item["File"].casefold() not in paths)
        write_json(seed, {"FileVersion": 1, "Assets": items})
        records[name] = {"blend": str(blend.relative_to(SAMPLE).as_posix()), "blendSHA256": receipt["SourceSHA256"],
                       "glbSHA256": glb_hash, "archive": archive.name, "archiveSHA256": digest(archive),
                       "glbBytes": glb.stat().st_size, "compressedBytes": archive.stat().st_size,
                       "blender": receipt["Blender"], "collection": receipt["Collection"],
                       "applyModifiers": receipt["ApplyModifiers"], "bridge": receipt["key"]["bridge"],
                       "tangentFrames": receipt.get("TangentFrames", {})}
    write_json(manifest, {"Version": 1, "Assets": records})


def export(blender, work, names, force=False):
    env = environment(work)
    work.mkdir(parents=True, exist_ok=True)
    outputs = {}
    bridge_identity = "".join(digest(BRIDGE.with_name(name)) for name in
                              (BRIDGE.name, "AntGltfExtras.py", "AntSkinMerge.py", "AntTangentFrames.py"))
    published = PUBLISHED / "manifest.json"
    records = json.loads(published.read_text(encoding="utf8"))["Assets"] if published.is_file() else {}
    version = None
    for name in names:
        source = SAMPLE / "SourceArt" / ASSETS[name] / (name + ".blend")
        target = work / "glb" / (name + ".glb")
        target.parent.mkdir(parents=True, exist_ok=True)
        receipt = target.with_suffix(".json")
        record = records.get(name)
        if not source.is_file():
            raise FileNotFoundError(f"Missing {source.name}. Run Setup.bat at the repository root first.")
        source_hash = digest(source)
        if not force and record and record["blendSHA256"] == source_hash:
            if not target.is_file() or digest(target) != record["glbSHA256"]:
                restore_published(record, target)
            write_json(receipt, {"Blender": record["blender"], "Source": str(source), "SourceSHA256": source_hash,
                       "GLB": str(target), "GLBSHA256": record["glbSHA256"], "Collection": record["collection"],
                       "ApplyModifiers": record["applyModifiers"], "TangentFrames": record["tangentFrames"],
                       "Origin": "published GLB", "key": {"bridge": record["bridge"], "blend": source_hash}})
            outputs[name] = target
            print(f"{name}  published {target.stat().st_size:,} bytes", flush=True)
            continue
        if not blender:
            raise ValueError(f"{name} needs a new export. Supply --blender with the path to blender.exe.")
        if version is None:
            version = subprocess.check_output([str(blender), "--version"], cwd=work, env=env, text=True, **hidden_process()).splitlines()[0]
        key = {"blend": source_hash, "bridge": bridge_identity, "blender": version}
        existing = json.loads(receipt.read_text(encoding="utf-8")) if receipt.is_file() else {}
        if force or existing.get("key") != key or not target.is_file() or existing.get("GLBSHA256") != digest(target):
            command = [blender, "--background", "--factory-startup", "--disable-autoexec", source, "--threads", "8",
                     "--python-exit-code", "13", "--python", BRIDGE, "--", "--glb-only", "--output", target,
                     "--collection", "Export", "--expected-source-sha256", key["blend"], "--report", receipt]
            if ASSETS[name] != "People":
                command.append("--apply-modifiers")
            run(command, work / "logs" / (name + "-export.log"), work, env)
            record = json.loads(receipt.read_text(encoding="utf-8"))
            record["key"] = key
            write_json(receipt, record)
        outputs[name] = target
        print(f"{name}  {target.stat().st_size:,} bytes", flush=True)
    return outputs


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--blender", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--reexport", action="store_true")
    parser.add_argument("assets", nargs="*")
    args = parser.parse_args()
    if unknown := set(args.assets) - ASSETS.keys():
        parser.error("Unknown assets: " + ", ".join(sorted(unknown)))
    export(args.blender.resolve(), args.work.resolve(), args.assets or ASSETS, force=args.reexport)
