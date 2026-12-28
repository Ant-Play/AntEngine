"""Publish a local, offline A/B viewer from the output of VerifyFoxtail."""
from pathlib import Path
import argparse
import json
import numpy as np

from PrepareArt import digest, write_json
from VerifyFoxtail import CHANGES, read
from VerifyTown import ppm, save_png

LABELS = {
    "nora":"Nora · 咖啡店主", "june":"June · 摄影师", "tess":"Tess · 影院经理",
    "parked":"车漆与路缘", "arrival":"主街全景", "garden":"山坡花园", "coffee":"餐馆吧台",
    "standard":"报箱和晨报", "meter":"停车计时器", "sash":"二层花箱", "lamp":"前灯玻璃", "axle":"轮圈与胎壁",
}
STUDIES = {
    "camera":"摄影响应", "near":"近场漫反射", "radius":"局部灯半影", "wind":"风动",
    "ssr":"屏幕空间反射", "taa":"时域抗锯齿", "probes":"漫反射全局光照", "lamps":"局部灯阴影",
    "diffusion":"皮肤扩散", "focus":"近景对焦",
}


def measure(root, output):
    folder = output / "studies"
    folder.mkdir(parents=True, exist_ok=True)
    shots = {}
    versions = {}
    for build, studies in (("previous", ("control","portraits","details")), ("current", CHANGES)):
        for study in studies:
            base = root / build / study
            receipt = read(base / "shots.json")
            identity = [receipt["manifest"], receipt["exe"]]
            if identity != versions.setdefault(build, identity) or receipt["overrides"] != CHANGES[study]:
                raise ValueError(f"Mixed package or overrides in {base}")
            previous = output / "studies.json"
            if previous.exists() and read(previous)["packages"].get(build) != identity:
                raise ValueError(f"{output} already contains a review of another package")
            if build == "current" and not receipt["featuresChecked"]:
                raise ValueError(f"Unverified settings in {base}")
            for key, image in receipt["images"].items():
                frame = base / image["file"]
                if digest(frame) != image["sha256"]:
                    raise ValueError(f"Changed capture {frame}")
                dest = folder / f"{build}-{study}-{key}.png"
                save_png(dest, *ppm(frame))
                shots[build,study,key] = dict(file=dest.relative_to(output).as_posix(), source=frame, sha256=digest(dest),
                    tick=image["frame"], route=receipt["route"], preset=receipt["preset"], clip=receipt["clips"].get(key))
    rows = []
    def pair(group, label, left, right, a, b, match=True):
        x, y = shots[a], shots[b]
        if x["route"] != y["route"] or x["preset"] != y["preset"] or (match and x["tick"]!=y["tick"]):
            raise ValueError(f"Unmatched exposures {a}, {b}")
        if x["clip"] != y["clip"]:
            raise ValueError(f"Unmatched animation {a}, {b}")
        u, v = [np.frombuffer(ppm(frame["source"])[2], np.uint8).astype(np.int16) for frame in (x,y)]
        delta = np.abs(u-v).reshape((-1,3))
        rows.append(dict(group=group, name=label, a=left, b=right, old=x["file"], new=y["file"],
                         sha256=[x["sha256"],y["sha256"]], route=x["route"], frames=[x["tick"],y["tick"]],
                         clip=x["clip"], average=float(delta.mean()), changed=float(np.mean(delta.max(axis=1)>8))))
    for group, scope in (("人物近景","portraits"),("街区细节","details"),("街道光影","control")):
        for build,study,key in shots:
            if build == "previous" and study == scope:
                pair(group,LABELS[key],"Silver","Foxtail",(build,study,key),("current",study,key))
    for person, action in (("nora","递托盘"), ("june","举相机"), ("tess","迎宾")):
        for side, title in (("early","起势"),("late","收势")):
            pair("职业动作", LABELS[person]+" · "+action,title,"中段",
                 ("current","acting",person+"-action-"+side), ("current","acting",person+"-action-peak"),False)
    for study,title in STUDIES.items():
        for build,mode,key in shots:
            if build!="current" or mode!=study:
                continue
            control="portraits" if mode in ("diffusion","focus") else "control"
            off,on=("默认景深","0.795 m · f/2.8") if mode=="focus" else ("关闭","启用")
            pair(title, LABELS[key],off,on, ("current",control,key) if mode=="focus" else (build,mode,key),
                 (build,mode,key) if mode=="focus" else (build,control,key))
    report=dict(packages=versions, shots=len(shots), rows=rows)
    write_json(output / "studies.json",report)
    source = Path(__file__).with_name("FoxtailReview.html").read_text(encoding="utf8")
    if not (output / "index.html").is_file():
        source = source.replace('href="index.html">主街与 Cycles 对照 ↗','href="studies.json">查看采样数据 ↗')
    (output / "switches.html").write_text(source.replace("@CAPTURES@",json.dumps(report,ensure_ascii=False)),encoding="utf8")
    print(len(shots), "verified frames,", len(rows), "matched pairs")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args=parser.parse_args()
    measure(args.work,args.output)
