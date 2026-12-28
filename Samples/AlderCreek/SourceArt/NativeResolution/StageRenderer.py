"""Refresh runtime code on an immutable, verified asset cook without duplicating payloads."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import sys

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from PrepareArt import digest, environment, run, write_json
from SourceArt.NativeResolution.Measure import read

VARIANTS = ("PortableStage", "Stage", "ReferenceStage")
GENERATED = {"Manifest.json", "Runtime.antproject", "AntRuntime.exe", "Shaders/AntBuiltin.ashlib"}


def refresh(source, destination, binaries, variant):
    old = source/variant
    work = destination/variant
    manifest = read(old/"Manifest.json")
    project = read(old/"Runtime.antproject")
    source_report = source/(variant+".cook.json")
    info = read(source_report)
    files = info["StageFiles"]
    old_hash = digest(old/"Manifest.json")
    if (info["SourceProjectSha256"] != digest(SAMPLE/"AlderCreek.antproject")
            or old_hash != project["Manifest"]["Sha256"] or old_hash != info["ManifestSha256"]
            or files.keys() != {p.relative_to(old).as_posix() for p in old.rglob("*") if p.is_file()}
            or not GENERATED.issubset(files) or manifest["Executable"]["Path"] != "AntRuntime.exe"
            or manifest["ShaderArtifact"]["Path"] != "Shaders/AntBuiltin.ashlib"):
        raise ValueError(f"Unrecognized source cook {old}")
    work.mkdir()
    def copy_checked(name):
        src = old/name
        out = work/name
        if (not src.resolve(strict=True).is_relative_to(old) or src.resolve() != src
                or src.stat().st_size != files[name]["Bytes"] or digest(src) != files[name]["Sha256"]):
            raise ValueError(f"Source file changed: {name}")
        out.parent.mkdir(parents=True, exist_ok=True)
        if name in {"Manifest.json", "Runtime.antproject"}:
            return
        if name in GENERATED:
            shutil.copyfile(binaries/name, out)
        elif name.startswith("Assets/"):
            os.link(src, out)
        else:
            shutil.copyfile(src, out)
    with ThreadPoolExecutor(max_workers=4) as workers:
        list(workers.map(copy_checked, files))
    for part in ("Executable", "ShaderArtifact"):
        item = manifest[part]
        item["Sha256"] = digest(work/item["Path"])
    write_json(work/"Manifest.json", manifest)
    actual = digest(work/"Manifest.json")
    project["Manifest"]["Sha256"] = actual
    write_json(work/"Runtime.antproject", project)
    for name in GENERATED:
        files[name] = dict(Bytes=(work/name).stat().st_size, Sha256=digest(work/name))
    info.update(PublishedDirectory=str(work), ManifestSha256=actual, ReusedIdenticalPublication=False,
                RuntimeRefresh=dict(sourceManifest=old_hash, sourceCook=digest(source_report),
                                    sharedAssetFiles=sum(name.startswith("Assets/") for name in files),
                                    replacedFiles=sorted(GENERATED)))
    write_json(destination/(variant+".cook.json"), info)
    verify = destination.parent/"validation"/variant
    verify.mkdir(exist_ok=False, parents=True)
    run([work/"AntRuntime.exe", "--rhi=null", "--validate-only", "--log="+str(verify/"player.log")],
        verify/"run.log", verify, environment(verify))
    print(variant, actual, len(files), "files", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("source", "target", "binaries"):
        parser.add_argument("--"+name, type=Path, required=True)
    opts = parser.parse_args()
    src, bins, dst = opts.source.resolve(strict=True), opts.binaries.resolve(strict=True), opts.target.resolve()
    if dst.exists() or dst.is_relative_to(src) or dst.is_relative_to(bins) or dst.drive != src.drive:
        raise ValueError("Use a new, separate destination on the source volume")
    dst.mkdir(parents=True)
    for kind in VARIANTS:
        refresh(src, dst, bins, kind)
