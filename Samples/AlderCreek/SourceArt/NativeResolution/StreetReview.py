"""Audit the packaged R33 player, retain native timing and build the offline camera viewer."""
import argparse
import json
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from PrepareArt import digest, write_json
from SourceArt.NativeResolution.Capture import SIZES
from SourceArt.NativeResolution.CameraReview import photos, ensure_run
from SourceArt.NativeResolution.Measure import read
from SourceArt.NativeResolution.Playback import verify
from SourceArt.NativeResolution.Report import packages, require
from SourceArt.NativeResolution.StageRenderer import GENERATED


def regression(work):
    tests = {}
    for suite in ("retest","optics"):
        path=work/"test"/suite/"suite.xml"
        node=ET.parse(path).getroot()
        names=[test.get("name") for test in node.findall("testcase")]
        require(len(names)==int(node.attrib["tests"])>0 and
                not any(int(node.get(key,0)) for key in ("failures","errors","skipped","disabled")),
                f"Test failure in {suite}")
        tests[suite]=dict(sha256=digest(path), names=names)
    require({"AntD3D12RHITests","AntDynamicLightingProof","AntVirtualRenderingProof"} <= set(tests["retest"]["names"])
            and "ShaderArtifactLayoutRejects_surface" in tests["optics"]["names"], "Missing GPU or shader tests")
    marker="EmitterResponseProof "
    output=(work/"test/retest/output.log").read_text(encoding="utf-8", errors="replace")
    proof=[json.loads(s.split(marker)[1]) for s in output.splitlines() if marker+"{" in s]
    require(len(proof)==1 and proof[0]["front"]>proof[0]["matteFront"]>proof[0]["edge"]+10 and
            abs(proof[0]["matteFront"]-proof[0]["matteEdge"])<=3, "Invalid emissive diffuser control")
    tests["emitter"]=proof[0]
    return tests


def check_images(baseline, work, old, stage):
    visual = {}
    for height, width in SIZES.items():
        h=str(height)
        folder=work/"gallery"/h
        visual[h] = {}
        for key in ("day","blue"):
            require((folder/key/"comparison.json").is_file(), "Missing camera metrics")
            visual[h][key]=photos(old, stage, work/"gallery",height,key,baseline)
        current, previous=folder/"motion", baseline/"movement"/h/"new"
        ensure_run(stage,current,height)
        ensure_run(old,previous,height)
        info=read(current/"comparison.json")
        require(info["before"]==digest(old/"Manifest.json") and info["after"]==digest(stage/"Manifest.json")
                and info["camera"]==read(previous/"continuity.json")["camera"]==read(current/"continuity.json")["camera"]
                and info["resolution"]==[width,height] and len(info["regions"])==6
                and info["holdFrames"]==11 and info["movingFrames"]==17, "Different movement controls")
        visual[h]["motion"]=info
    return visual


def validate_runs(work, products, installed):
    checked=work/"checked"
    active=products["PortableStage"]
    receipts={}
    for kind in ["Stage","ReferenceStage","Zip"] + (["Installed"] if installed else []):
        path=checked/"smoke"/kind/"receipt.json"
        require(read(path)["manifest"]==products.get(kind,active)["manifest"], "Different player "+kind)
        receipts[kind]=digest(path)
    validation=read(checked/"4k/receipt.json")
    timing=read(checked/"4k/timing.json")
    require(validation["manifest"]==active["manifest"] and validation["validation"]=="required"
            and timing["success"] and timing["mode"]["validation"] and validation["resolution"]==[3840,2160]
            and validation["submitted"]==timing["overall"]["submittedFrames"]==168,
            "Missing D3D12 validation")
    archive=read(checked/"retail-zip.json")
    require(archive["stage"]==active["manifest"] and archive["executable"]==active["player"]
            and archive["verifiedExtractedFiles"]==active["files"] and digest(Path(archive["file"]))==archive["sha256"],
            "Unverified retail archive")
    if installed:
        publish=read(checked/"delivery.json")
        launch=read(checked/"installed/launch.json")
        require(publish["slotPreserved"] and publish["packages"]==products and launch["hidden"]
                and launch["manifest"]==active["manifest"] and launch["player"]==active["player"]
                and {tuple(v["resolution"]) for v in launch["samples"].values()}=={(w,h) for h,w in SIZES.items()}
                and digest(Path(publish["archive"]["file"]))==archive["sha256"], "Installed files or saves changed")
        receipts["launch"]=digest(checked/"installed/launch.json")
    return dict(startup=receipts, validation=validation, archive={k:v for k,v in archive.items() if k!="file"})


def publish(work, baseline, installed, output):
    q=work/"checked"
    old, stage=[p/"delivery/PortableStage" for p in (baseline,work)]
    require(baseline.name=="r32" and work.name=="r33","Unexpected local viewer paths")
    products, change=packages(old,stage,q,33)
    for name in products:
        source=baseline/"delivery"/(name+".cook.json")
        release=read(work/"delivery"/source.name)
        prior=read(source)["StageFiles"]
        table=release["StageFiles"]
        require(prior.keys()==table.keys() and {k for k in table if prior[k]!=table[k]}==GENERATED
                and release["RuntimeRefresh"]["sourceCook"]==digest(source)
                and release["ManifestSha256"]==products[name]["manifest"], "Changed cook payload")
    tests=regression(work)
    media=check_images(baseline,work,old,stage)
    runs=validate_runs(work,products,installed)
    data=verify(work,baseline)
    report=dict(version="R33",baseline="R32",packages=products,content=change,tests=tests,**runs,
                measurement=data,visual=media,installedVerified=installed,verification="passed",
                method=dict(hidden=True,clock="wall time between Present returns",warmupFrames=120,
                            short4kOrder="ABBA",temporal="11 held frames and 17-frame dolly with a 64 mm displacement"))
    write_json(q/"results.json",report)
    token="/*DATA*/null"
    template=(HERE/"StreetReview.html").read_text(encoding="utf-8")
    require(template.count(token)==1, "Missing report placeholder")
    embedded=json.dumps(dict(visual=media,measurement=data),ensure_ascii=False,allow_nan=False,
                        separators=(",",":")).replace("<", r"\u003c")
    (q/"index.html").write_text(template.replace(token,embedded),encoding="utf-8")
    if output:
        write_json(output,report)
    print(report["version"],products["PortableStage"]["manifest"],"installed",installed)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ("work","baseline"):
        parser.add_argument("--"+name,type=Path,required=True)
    parser.add_argument("--installed",action="store_true")
    parser.add_argument("--output",type=Path)
    args=parser.parse_args()
    publish(args.work.resolve(strict=True), args.baseline.resolve(strict=True), args.installed, args.output)
