"""Rebuild the offline R24/R25 review after checking the render receipts."""
import argparse
import json
from pathlib import Path
import re
from statistics import mean
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from PrepareArt import digest


def read(path):
    return json.loads(path.read_bytes())


def verify_images(directory, report, catalog, details):
    expected = {"old": report["baseline"], "new": report["packages"]["PortableStage"]["manifest"]}
    for preset, suffix in (("afternoon", ""), ("blue-hour", "-night")):
        entry = report["pairs"][preset]
        names = entry["views"]
        if len(set(names)) != entry["count"] or not set(names) <= set(catalog):
            raise ValueError(f"Camera coverage mismatch for {preset}")
        if not suffix and set(catalog) != set(names):
            raise ValueError("Missing afternoon views")
        for route, extra in (("route", ""), ("detailRoute", "-detail")):
            group = [k for k in names if (k in details) == bool(extra)]
            for version, manifest in expected.items():
                folder = directory.parent / "runs" / (version + extra + suffix)
                receipt = read(folder / "receipt.json")
                if (digest(folder / "route.json") != entry[route] or receipt["route"] != entry[route]
                        or receipt["preset"] != preset or list(receipt["shots"]) != group
                        or receipt["manifest"] != manifest):
                    raise ValueError(f"Wrong build or capture route at {folder}")
                for i, key in enumerate(group, start=1):
                    shot = receipt["shots"][key]
                    if (not re.fullmatch(r"[A-Za-z0-9_-]+", key) or shot["frame"] != 56 * i
                            or digest(folder / (key + ".png")) != shot["image"]):
                        raise ValueError(f"Unverified image {folder}/{key}")


def values(report, details):
    cadence = report["cadence"]
    comparison = report["costs"]["cadence"]
    if cadence["order"] != ["R24", "R25", "R25", "R24"]:
        raise ValueError("Expected the R25 four-run comparison")
    pairs = {"R24": (0, 3), "R25": (1, 2)}
    slow = []
    for name, indices in pairs.items():
        stats = [cadence["submissionIntervals"][i] for i in indices]
        slow.append([name, sum(s["over33_33ms"] for s in stats), *[s["maxMs"] for s in stats]])
    motion = {}
    for view, fields in report["continuity"][0]["measurements"].items():
        for key in fields["hold"]:
            motion[key] = [r["measurements"][view][segment][key]["meanAbs8bit"]
                           for segment in ("hold", "dolly") for r in report["continuity"]]
    passes = {k: comparison["cpu"][k] for k in (
        "cpuCriticalToSubmit", "drawPacket", "commandRecording", "graphCompile")}
    for key in ("SwapChainSceneBasePass", "SwapChainSceneBasePass.ThinGlass",
                "DiffuseGI.TraceProbes", "LocalShadow.RenderFaces", "Temporal.Resolve", "VirtualGeometry.Select"):
        if key in comparison["gpuPasses"]:
            passes[key] = comparison["gpuPasses"][key]
    tails = []
    district = {}
    for mode, key in (("live", "streaming"), ("locked", "district")):
        district[mode] = report[key]["overallMs"]
        for name, indices in pairs.items():
            samples = [report[key]["samples"][i]["overall"] for i in indices]
            tails.append([mode, name, round(mean(s["p99Ms"] for s in samples), 3), *[s["maxMs"] for s in samples]])
    district.update(report["district"]["timingsMs"])
    return dict(metrics=cadence["metrics"], night=report["pairs"]["blue-hour"]["views"], details=details,
                motion=motion, passes=passes, district=district, tails=tails, slow=slow)


def build(directory):
    report = read(directory / "results.json")
    template = (HERE / "Review.html").read_text(encoding="utf-8")
    if report["variant"] != "R25" or report["verification"] != "passed":
        raise ValueError("A completed R25 verification is required")
    labels = json.loads(re.search(r"const views=([\s\S]*?);\nconst el=", template)[1])
    details = list(read(HERE / "Details.json"))
    verify_images(directory, report, [row[0] for row in labels], details)
    for link in re.findall(r'href="(.*?)"', template):
        target = (directory / link).resolve(strict=True)
        if not target.is_relative_to(directory) or not target.is_file():
            raise ValueError(f"Review artifact is outside this run: {link}")
    data = json.dumps(values(report, details), allow_nan=False).replace("<", r"\u003c")
    if template.count("/*REVIEW_DATA*/null") != 1:
        raise ValueError("Missing data slot")
    output = directory / "index.html"
    output.write_text(template.replace("/*REVIEW_DATA*/null", data), encoding="utf-8")
    print(output, sum(v["count"] for v in report["pairs"].values()), "verified pairs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--checked", type=Path, required=True)
    build(parser.parse_args().checked.resolve(strict=True))
