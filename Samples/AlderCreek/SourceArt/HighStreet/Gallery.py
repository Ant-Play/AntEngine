"""Rebuild the offline R25 to R26 review from native captures and checked timings."""
import argparse
import json
from pathlib import Path
import re
from statistics import mean
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from PrepareArt import digest

ROAD = [
    ("north", "北侧坡道", "检查防滑板如何贴合坡面，以及车辙方向的标线磨损。"),
    ("amber", "防滑板近景", "斜看凸点轮廓、板缝、角部螺钉与露出的金属。"),
    ("rails", "轨槽边缘", "观察钢轨两侧的槽口、横坡和不规则的漆面剥落。"),
    ("alder", "路边落叶", "同一排街树的落叶按位置分区，可放大看叶柄、脉络和卷曲边缘。"),
    ("ladder", "人行横道", "对比路面标线磨损、树影和电车轨道。"),
    ("inlet", "排水口", "看落叶与井盖、根部和路沿之间的搭接。"),
    ("south", "影院一侧坡道", "背光下看铸件边缘与路面的接触。"),
    ("passage", "横过主街", "从另一侧回看街口。路面与附近门面共用同一套照明。"),
]


def read(path):
    return json.loads(path.read_bytes())


def catalog():
    legacy = (HERE.parent / "FoundryWalk/Review.html").read_text(encoding="utf-8")
    entries = json.loads(re.search(r"const views=([\s\S]*?);\nconst el=", legacy)[1])
    details = read(HERE.parent / "FoundryWalk/Details.json")
    road = read(HERE / "Crossings.json")
    if {p[0] for p in ROAD} != set(road):
        raise ValueError("Missing street caption")
    return ([[k, title, hint, "-road", "road"] for k, title, hint in ROAD] +
            [[k, title, hint, "-detail" if k in details else "", zone] for k, title, hint, zone in entries])


def inspect_images(directory, before, after):
    catalog_rows = catalog()
    keys = {r[0] for r in catalog_rows}
    if len(keys) != len(catalog_rows):
        raise ValueError("Duplicate camera labels")
    counts, routes = {}, {}
    for suffix, preset in (("", "afternoon"), ("-night", "blue-hour")):
        seen = set()
        for group in ("-road", "", "-detail"):
            prior = None
            for version, stage in (("old", before), ("new", after)):
                folder = directory.parent / "runs" / (version + group + suffix)
                rec = read(folder / "receipt.json")
                if (rec["manifest"] != stage or rec["preset"] != preset
                        or rec["route"] != digest(folder / "route.json")):
                    raise ValueError(f"Mismatched capture at {folder}")
                sequence = [(k, f["frame"]) for k, f in rec["shots"].items()]
                identity = (rec["route"], sequence)
                if prior is not None and prior != identity:
                    raise ValueError(f"Frame mismatch at {folder}")
                allowed = {r[0] for r in catalog_rows if r[3] == group}
                for i, (key, frame) in enumerate(sequence, start=1):
                    if (key not in allowed or frame != i * 56 or
                            digest(folder / (key + ".png")) != rec["shots"][key]["image"]):
                        raise ValueError(f"Invalid image {key} at {folder}")
                prior = identity
                if version == "new":
                    seen.update(rec["shots"])
                    routes[version + group + suffix] = dict(route=rec["route"], frames=sequence)
        counts[preset] = len(seen)
        if suffix:
            for row in catalog_rows:
                row.append(row[0] in seen)
        elif seen != keys:
            raise ValueError("Missing daytime view")
    if any(not any(r[5] for r in catalog_rows if r[4] == zone) for zone in {r[4] for r in catalog_rows}):
        raise ValueError("A gallery tab has no evening views")
    return catalog_rows, dict(counts=counts, routes=routes)


def page_data(directory, report):
    before, after = report["baseline"], report["packages"]["PortableStage"]["manifest"]
    rows, proof = inspect_images(directory, before, after)
    if json.dumps(proof, sort_keys=True) != json.dumps(report["pictures"], sort_keys=True):
        raise ValueError("Pictures no longer correspond to the report")
    district, live = report["district"], report["streaming"]
    short = [x["submission"] for x in read(directory / "profiles.json")]
    runs = {"主街": short,
            "街区 · 异步加载": [r["overall"] for r in live["samples"]],
            "街区 · 等待加载": [r["overall"] for r in district["samples"]]}
    # Each row juxtaposes the old and new timings for the same statistic.
    def columns(values):
        return [values[i] for i in (0, 2, 1, 3)]
    def pair(series, field, op=mean):
        return [op(series[i][field] for i in indices) for indices in ((0, 3), (1, 2))]
    routes = [[n, *pair(samples, "p50Ms"), *pair(samples, "p95Ms")] for n, samples in runs.items()]
    tails = [[n, *pair(samples, "p99Ms"), *pair(samples, "maxMs", max)] for n, samples in runs.items()]
    for key, name in (("storefronts", "北街橱窗"), ("diner", "餐馆"), ("crossing", "横过主街"), ("cinema", "影院")):
        routes.append([name, *columns(district["timingsMs"][key])])
    costs = []
    for scope, key, name in (("cpu", "cpuCriticalToSubmit", "CPU 提交前"),
                             ("cpu", "drawPacket", "CPU 绘制准备"),
                             ("cpu", "commandRecording", "CPU 命令录制"),
                             ("gpuPasses", "SwapChainSceneBasePass", "GPU 主绘制"),
                             ("gpuPasses", "VirtualShadow.RenderPages", "GPU 虚拟阴影"),
                             ("gpuPasses", "LocalShadow.RenderFaces", "GPU 局部阴影"),
                             ("gpuPasses", "DiffuseGI.TraceProbes", "GPU 间接光")):
        costs.append([name, *columns(report["cadence"][scope][key])])
    gpu = [p["timing"]["gpuFrame"] for p in read(directory / "profiles.json")]
    costs.insert(3, ["GPU 整帧", *pair(gpu, "p50Ms"), *pair(gpu, "p95Ms")])
    motion = []
    labels = dict(glass="药房玻璃", bottles="药房货架", window="面包店玻璃", door="面包店门口", lamps="影院雨棚", wall="影院墙面")
    for key, label in labels.items():
        m = report["continuity"]["regions"][key]
        motion.append([label, *(m[version][field] for field in ("heldMeanRGB", "dollyMeanRGB")
                                for version in ("before", "after")), m["dollyEdgeRatio"]])
    table = [report["shadowStats"][i] for i in (1, 2)]
    uploads = sum(s["updates"] for s in table)
    allocations = sum(s["allocations"] for s in table)
    ranges = report["wind"]["totals"]["ranges"]
    fraction = 100 * ranges["windRejectedTriangles"] / ranges["windInputTriangles"]
    maximum = max(v["peak"] for v in report["residentWind"]["shots"].values())
    switches = report["switches"]
    def sync_samples(name):
        return "、".join(f"{s['syncMs']:.2f}" for s in report["onEntry"][name])
    notes = dict(
        syncNote=f"载入山坡街区时，场景同步由一次性准备分段时的 {sync_samples('R26_before_budget')} 毫秒，降至按视图分批处理后的 {sync_samples('R26')} 毫秒。这里列出两轮的单帧值。",
        pageNote=f"新版两次主街测试共 1,200 帧。方向光虚拟阴影页表发生 {uploads:,} 次更新，共分配 {allocations} 次缓冲。每次只上传映射使用的范围。",
        windNote=f"风动投影测试覆盖八个机位。保持 {ranges['windFaces']:,} 次动态阴影面更新，剔除 {fraction:.1f}% 的候选风动三角形。这个比例只描述投影阶段的提交量。全驻留版另外核对了三个机位，最大通道差为 {maximum}。",
        switchNote=f"对独立的隐藏窗口连续发送四次 F6。{switches['presented']} 帧期间，直接光与 GI 都保留了 {switches['lights']} 盏局部光。")
    return dict(views=rows, routes=routes, tail=tails, costs=costs, motion=motion, notes=notes)


def build(directory):
    report = read(directory / "results.json")
    if report["variant"] != "R26" or report["verification"] != "passed":
        raise ValueError("Need a verified R26 run")
    template = (HERE / "Review.html").read_text(encoding="utf-8")
    if "postInstall" in report:
        shot = "installed-default/start.png"
        if digest(directory / shot) != report["postInstall"]["startup"]["png"]:
            raise ValueError("Stale startup view")
        template = template.replace("<!--START_FRAME-->", f'<a href="{shot}" target="_blank" rel="noopener">开场原图</a>')
    for link in re.findall(r'href="(.*?)"', template):
        path = (directory / link).resolve(strict=True)
        if not path.is_relative_to(directory) or not path.is_file():
            raise ValueError(f"Invalid local report link {link}")
    data = json.dumps(page_data(directory, report), allow_nan=False).replace("<", r"\u003c")
    if template.count("/*REVIEW_DATA*/null") != 1:
        raise ValueError("Missing review slot")
    target = directory / "index.html"
    target.write_text(template.replace("/*REVIEW_DATA*/null", data), encoding="utf-8")
    print("Checked gallery", target, flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--checked", type=Path, required=True)
    build(p.parse_args().checked.resolve(strict=True))
