"""Audit two packaged versions, emit a portable JSON record and local comparison page."""
import argparse
import json
from pathlib import Path
from statistics import mean
import sys
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from PrepareArt import digest, write_json
from SourceArt.NativeResolution.Capture import VIEWS, SIZES
from SourceArt.NativeResolution.Measure import group, read
from SourceArt.NativeResolution.Sections import sections
from SourceArt.NativeResolution.ResourceLifetime import diagnostics

TITLES = ["主街入口", "斑马线与防滑板", "水果店", "窗下花箱", "药房橱窗", "餐馆卡座",
          "餐馆门厅", "餐馆吧台", "影院灯牌", "售票大厅", "沿街停车位", "树冠与屋檐"]
STAGES = ["Stage", "ReferenceStage", "PortableStage"]


def require(condition, message):
    if not condition:
        raise ValueError(message)


def packages(a, b, checked, revision):
    reports = {}
    for kind in STAGES:
        root = b.parent / kind
        r = read(checked/(kind+"-receipt.json"))
        for k, path in (("manifest", "Manifest.json"), ("player", "AntRuntime.exe"),
                        ("game", "Game/AlderCreek.Game.dll"), ("shaders", "Shaders/AntBuiltin.ashlib")):
            require(digest(root/path) == r[k], f"Invalid {kind} {k}")
        reports[kind] = r
    manifests = [read(stage/"Manifest.json") for stage in (a, b)]
    require(manifests[0]["Assets"] == manifests[1]["Assets"], "Asset set or dependency graph changed")
    tables = [read(stage.with_suffix(".cook.json"))["StageFiles"] for stage in (a, b)]
    changes = sorted(k for k in set(tables[0]) | set(tables[1]) if tables[0].get(k) != tables[1].get(k))
    allowed = {"AntRuntime.exe", "Shaders/AntBuiltin.ashlib", "Manifest.json", "Runtime.antproject"}
    if revision == 27:
        allowed.update(("Game/Play.cmd", "Game/Play-1440p.cmd", "Game/Play-2160p.cmd"))
    require(set(changes) == allowed, f"Unexpected changes in portable kit: {changes[:12]}")
    for rel in ("Game/rendering.json", "Game/gameplay.json", "Game/regions.json", "Game/AlderCreek.Game.dll"):
        require(digest(a/rel) == digest(b/rel), f"Changed player data: {rel}")
    return reports, dict(assets=len(manifests[0]["Assets"]), changedPaths=changes,
        rendering=digest(b/"Game/rendering.json"), previousManifest=digest(a/"Manifest.json"),
        previousPlayer=digest(a/"AntRuntime.exe"), previousShaders=digest(a/"Shaders/AntBuiltin.ashlib"))


def compare_routes(folder, manifests, report, page):
    settings, identity = None, None
    for route in ("street", "district"):
        report[route] = {}
        page[route] = {}
        for h, width in SIZES.items():
            work = folder/route/str(h)
            s = read(work/"summary.json")
            a, b = manifests
            c = s["costs"]
            require(s["route"] == route and c["manifests"] == [a,b,b,a] and c["waitRegions"] == (route == "street")
                    and s["resolution"] == f"{width}x{h}", f"Wrong input in {work}")
            if settings is None:
                settings = c["quality"]
                identity = (c["adapter"], s["runs"][0]["driver"])
            require(settings == c["quality"] and all(settings[k] for k in ("vt", "vg", "vsm", "gi")),
                    "Inconsistent renderer settings")
            for i, sample in enumerate(s["runs"]):
                require((c["adapter"], sample["driver"]) == identity and
                        digest(work/str(i)/"profile.json") == sample["profile"] and
                        digest(work/str(i)/"timing.json") == sample["trace"], f"Stale run {work}/{i}")
                if i in (1, 2):
                    require(sample["accepted"] is not None and sample["pool"]["reservedBytes"] <= sample["pool"]["budgetBytes"],
                            f"Check transient budget or DXGI counters in {work}/{i}")
            runs = s["runs"]
            require(group([runs[0], runs[3]]) == s["before"] and group(runs[1:3]) == s["after"],
                    "Incorrect group statistics")
            entry = {k: s[k] for k in ("resolution", "framesPerRun", "before", "after")}
            entry.update(routeSHA256=c["route"], cpu=c["cpu"], gpuPasses=c["gpuPasses"])
            if route == "street":
                entry["sceneCosts"] = sections(work, s)
                for i, row in enumerate(runs):
                    timing = read(work/str(i)/"timing.json")
                    frames = timing["renderFeatures"]["frames"]
                    slowest = max(range(121,601), key=lambda f: row["intervalTraceMs"][f-121])
                    values = [r["virtualResources"] for r in frames]
                    prev, now = values[slowest-2:slowest]
                    row["feedbackDetails"] = dict(
                        slowestFrame=slowest, previousFeedbackFrame=prev["feedbackFrame"],
                        feedbackFrame=now["feedbackFrame"], skippedViews=now["feedbackSkippedViews"],
                        feedbackBytes=now["feedbackHostBytes"], processingMs=now["feedbackProcessMilliseconds"],
                        advancesOverOne=sum(y["feedbackFrame"] > x["feedbackFrame"]+1
                                            for x,y in zip(values[119:],values[120:])))
            report[route][str(h)] = dict(entry, samples=c["resourceSamples"],
                rawRuns=[{k:v for k,v in r.items() if k != "intervalTraceMs"} for r in runs],
                proof=digest(work/"summary.json"))
            page[route][str(h)] = dict(entry, curves=[r.get("intervalTraceMs") for r in runs])
    report.update(quality=settings, adapter=identity[0], driver=identity[1])
    page.update(adapter=identity[0], driver=identity[1])


def audit_images(root, manifests, report, page):
    q = root/"checked"
    visuals = read(q/"visual.json")
    report["visual"] = {}
    page.update(views=list(zip(VIEWS, TITLES, strict=True)), quality={}, motion={}, photos={})
    for h in map(str, SIZES):
        comparison = {**visuals[h], "repeat": read(q/f"repeat-{h}.json")}
        details = read(q/f"motion-{h}.json")
        require([details["before"], details["after"]] == manifests and details["resolution"][1] == int(h)
                and len(details["regions"]) == 6, "Invalid temporal proof")
        pairs, pages = {}, {}
        for key, data in comparison.items():
            lighting = "blue" if key == "blue" else "day"
            label = "settled" if key == "repeat" else "plates"
            require([data["before"],data["after"]] == manifests and data["resolution"][1] == int(h)
                    and set(data["photos"]) == set(VIEWS), "Invalid paired readback")
            pages[key] = {}
            for build, manifest in zip(("base", "new"), manifests):
                loc = root/label/build/h/lighting
                receipt = read(loc/"receipt.json")
                require(receipt["manifest"] == manifest and receipt["route"] == data["route"] == digest(loc/"camera.json")
                        and receipt["resolution"] == data["resolution"], "Wrong readback identity")
                timing = read(loc/"timing.json")
                require(timing["success"] and not timing["droppedAdditiveRegionChanges"] and
                        all(timing["renderFeatures"][k] for k in ("gi", "vt", "vg", "vsm")), "Inactive render path")
                samples = {r["frame"]: r["virtualResources"] for r in timing["renderFeatures"]["frames"]}
                require(not any(s["streamFailedPages"] for s in samples.values()), "Page transfer failed")
                pages[key][build] = {}
                for v in VIEWS:
                    require(digest(loc/(v+".png")) == receipt["shots"][v]["image"], "PNG changed")
                    # Trace features are decimated beyond 600 frames. Only attach
                    # page counts when the trace contains the exact capture frame.
                    frame = receipt["shots"][v]["frame"]
                    if frame in samples:
                        snapshot = samples[frame]
                        pages[key][build][v] = dict(frame=frame, resident=snapshot["textureResidentPages"],
                                                    missing=snapshot["textureMissingPages"])
            rows = list(data["photos"].values())
            pairs[key] = dict(pairs=len(rows), maxMean=max(x["meanAbs8bit"] for x in rows),
                maxOver8=max(x["over8"] for x in rows), maxChannelDelta=max(x["maxChannelDelta"] for x in rows),
                minEdgeRatio=min(x["edgeRatio"] for x in rows), maxEdgeRatio=max(x["edgeRatio"] for x in rows))
        mv = list(details["regions"].values())
        motion = dict(holdBefore=mean(r["before"]["heldMeanRGB"] for r in mv),
                      holdAfter=mean(r["after"]["heldMeanRGB"] for r in mv),
                      low=min(r["dollyEdgeRatio"] for r in mv), high=max(r["dollyEdgeRatio"] for r in mv))
        report["visual"][h] = dict(pairs, motion=motion, motionSHA256=digest(q/f"motion-{h}.json"),
                                   texturePages=pages)
        page["photos"][h] = {key: comparison[key]["photos"] for key in ("day", "blue", "repeat")}
        page["quality"][h] = dict(maxMean=max(pairs[v]["maxMean"] for v in ("day","blue")),
                                  maxOver8=max(pairs[v]["maxOver8"] for v in ("day","blue")),
                                  repeatMax=pairs["repeat"]["maxMean"])
        page["motion"][h] = motion

def evidence(q, packages, installed):
    manifest = packages["PortableStage"]["manifest"]
    files = {"4k/receipt": "manifest", "resize/resize": "manifest", "switches/switches": "manifest",
             "wind/proof": "manifest", "ranges/proof": "after", "foundry-walk": "manifest",
             "street/receipt": "manifestSHA256", "terrain/receipt": "manifestSHA256", "pose-test": "manifest",
             "cinema/lit/measurements": "stageManifest", "bank/shadow/measurements": "stageManifest",
             "cinema/gi/measurements": "stageManifest", "foyer-lights/lit/measurements": "stageManifest"}
    for case in ("order", "full", "ready", "drink", "resume", "resume-ready", "resume-drink",
                 "obstruct", "show", "photo", "return"):
        files["activities/"+case+"/proof"] = "package"
    if installed:
        files.update({"installed/launch": "manifest", "smoke/Installed/receipt": "manifest"})
        info = read(q/"delivery.json")
        require(info["slotPreserved"] and info["packages"] == packages, "Installation verification failed")
        require(read(q/"installed/launch.json")["player"] == packages["PortableStage"]["player"], "Player changed")
    receipts = {}
    for name, key in files.items():
        path = q/(name+".json")
        require(read(path)[key] == manifest, "Stale check "+name)
        receipts[name] = digest(path)
    for k in ("Stage", "ReferenceStage", "Zip"):
        path = q/"smoke"/k/"receipt.json"
        require(read(path)["manifest"] == packages["PortableStage" if k == "Zip" else k]["manifest"], k)
        receipts[k] = digest(path)
    archive = read(q/"retail-zip.json")
    require(archive["stage"] == manifest and archive["verifiedExtractedFiles"] == packages["PortableStage"]["files"]
            and archive["executable"] == packages["PortableStage"]["player"], "Wrong archive")
    tests = {}
    for group in ("joined","shaders"):
        path = q.parent/"test"/group/"suite.xml"
        x = ET.parse(path).getroot()
        require(all(x.get(k) == "0" for k in ("failures", "skipped", "disabled")), "Check CTest results")
        tests[group] = dict(names=[t.get("name") for t in x.findall("testcase")], sha256=digest(path))
        require(len(tests[group]["names"]) == int(x.get("tests")) > 0, "Incomplete CTest receipt")
    return dict(receipts=receipts, tests=tests, portableArchive={k:v for k,v in archive.items() if k!="file"})


def check_crossing(root, baseline, stage, revision):
    # A short trace allows us to cross-check the timing of the actual
    # allocation event, rather than inferring it from every 15th frame.
    def inspect(folder):
        data = read(folder/"transitions.json")
        require(digest(folder/"route.json") == data["route"], "District route changed")
        for name, sample in zip(("before","after"), data["samples"], strict=True):
            path = folder/name
            meta = read(path/"profile.json")
            trace = read(path/"timing.json")
            require(meta["manifest"] == sample["manifest"] and meta["route"] == data["route"] and
                    meta["resolution"] == "2560x1440" and not meta["waitRegions"] and trace["success"],
                    f"Unexpected district sample {path}")
            frames = trace["renderFeatures"]["frames"]
            require(len(frames) == meta["frames"] and not trace["droppedAdditiveRegionChanges"],
                    f"Partial trace {path}")
            first = next(f for f, active in sample["changes"] if active == 3)
            refit = frames[first+19]
            require(refit["frame"] == first+20, "Missing post-entry sample")
            sample.update(player=meta["exe"], shader=meta["shaders"],
                          peakLocalBytes=trace["overall"]["dxgiMemory"]["peakLocalBytes"],
                          firstArenaBytes=frames[0]["gi"]["staticArenaBytes"],
                          finalArenaBytes=frames[-1]["gi"]["staticArenaBytes"],
                          migrationBytes=sum(x["gi"]["staticGpuMigrationBytes"] for x in frames),
                          staticMsAtEntryPlus20=refit["gi"]["staticBuildMilliseconds"],
                          trace=digest(path/"timing.json"))
        return data
    final = inspect(root/"crossing")
    if revision >= 29:
        ids = [digest(folder/"Manifest.json") for folder in (baseline, stage)]
        require([s["manifest"] for s in final["samples"]] == ids, "Wrong transition builds")
        for name, sample in zip(("before","after"), final["samples"]):
            sample["diagnostics"] = diagnostics(root/"crossing"/name)
        check = read(root/"release-case/release.json")
        require(check["player"] == digest(stage/"AntRuntime.exe") and check["manifest"] == ids[1] and
                check["route"] == final["route"] == digest(root/"release-case/route.json"),
                "Different build or route used for release controls")
        require([s["inline"] for s in check["cases"]] == [True,False,False,True], "Wrong control order")
        for i, sample in enumerate(check["cases"]):
            folder = root/"release-case"/str(i)
            profile = read(folder/"profile.json")
            require(profile["manifest"] == ids[1] and profile["route"] == final["route"] and
                    profile["exe"] == check["player"] and not profile["waitRegions"] and
                    dict(inline=sample["inline"], **diagnostics(folder)) == sample,
                    "Mismatched lifetime proof")
        for key, flag in (("inline", True), ("worker", False)):
            for field in ("leaveSubmitMs", "leaveWorstMs", "next30WorstMs"):
                expected = mean(row[field] for row in check["cases"] if row["inline"] == flag)
                require(check[key][field] == round(expected,4), "Release control mean mismatch")
        return dict(finalBuilds=final, releaseControl=check)
    trial = inspect(root/"arenaCheck")
    require(trial["route"] == final["route"] and
            [r["manifest"] for r in final["samples"]] == [digest(p/"Manifest.json") for p in (baseline, stage)]
            and trial["samples"][1]["player"] == final["samples"][1]["player"] and
            trial["samples"][0]["shader"] == trial["samples"][1]["shader"] == final["samples"][1]["shader"],
            "Mismatch between trial and packaged renderer")
    return dict(capacityTrial=trial, finalBuilds=final)


def review_replay(root, baseline, stage):
    # Keep the original outlier in the benchmark. This is a separate set of
    # diagnostic runs, not a replacement for any of the four district samples.
    folder = root/"spike"
    data = read(folder/"replay.json")
    cases = data["cases"]
    require([c["label"] for c in cases] == ["original","R28","R29","R29","R28","R29"] and
            data["separateFromPrimary"] and [data["width"], data["height"]] == [3840,2160],
            "Inconsistent diagnostic replay")
    original = root/"recheck/district/2160/2"
    timed = read(original/"timing.json")
    require(digest(original/"timing.json") == cases[0]["trace"], "Changed primary trace")
    worst = max((r for r in timed["longestPresentIntervals"] if r["frame"] > 120),
                key=lambda r: r["presentIntervalMs"])
    require(abs(worst["presentIntervalMs"] - cases[0]["maxMs"]) < .01,
            "Mismatched peak interval")
    data["originalPeak"] = {k: worst[k] for k in (
        "frame", "presentIntervalMs", "cpuToSubmitMs", "fenceWaitMs", "gpuMs", "recordMs",
        "streamPumpMs", "sceneSyncMs")}
    for i, case in enumerate(cases[1:]):
        package = baseline if case["label"] == "R28" else stage
        loc = folder/str(i)
        require(case["manifest"] == digest(package/"Manifest.json") and
                case["player"] == digest(package/"AntRuntime.exe") and
                case["trace"] == digest(loc/"timing.json") and
                case["route"] == read(loc/"profile.json")["route"] == digest(folder/("path-1.json" if i==4 else "path-480.json")),
                "Mismatched diagnostic sample")
    require(cases[-1]["route"] == read(original/"profile.json")["route"], "Different full district replay")
    return data


def verify_telemetry(root, all_sizes=False):
    from SourceArt.NativeResolution.AdapterMonitor import inspect

    sizes = tuple(map(str, SIZES)) if all_sizes else ("2160",)
    data = {"periodMs": 60, "samples": []}
    for group_name in ("matrix", "recheck"):
        for name in ("street", "district"):
            for height in sizes:
                for i in range(4):
                    folder = root/group_name/name/height/str(i)
                    if (folder.parent/("adapter-"+str(i))/"clock.json").is_file():
                        data["samples"].append(dict(path=folder.relative_to(root).as_posix(), route=name,
                                                     height=height, group=group_name, version="after" if i in (1,2) else "before",
                                                     **inspect(folder)))
    if not data["samples"]:
        return None
    require(len(data["samples"]) == 16*len(sizes) and len({s["adapter"] for s in data["samples"]}) == 1,
            "Different monitor coverage across runs")
    return data


def opaque_costs(root, route, height, revision=31):
    """Sum durations on the same frame population, including paths that do not resolve."""
    runs = []
    for group_name in ("matrix", "recheck"):
        for index in range(4):
            folder = root/group_name/route/height/str(index)
            profile = read(folder/"profile.json")
            passes = profile["gpuPasses"]
            n = profile["frames"] - profile["warmup"]
            base = passes["SwapChainSceneBasePass"]
            light = passes.get("SwapChainSceneBasePass.SurfaceLighting", {})
            count = light.get("samples", 0)
            require(base["samples"] == n and 0 <= count <= n, "Incomplete opaque GPU costs")
            if (index in (0, 3) and revision == 31) or height == "1080":
                require(not count, "Unexpected extra lighting pass")
            elif route == "street":
                require(count == n, "Surface lighting inactive on main street")
            runs.append(dict(raster=base["meanMs"], resolve=light.get("meanMs", 0) * count/n, frames=n,
                             resolvedFrames=count))
    result = {}
    for label, order in (("before", (0,3,4,7)), ("after", (1,2,5,6))):
        counts = sum(runs[i]["frames"] for i in order)
        def average(field):
            return sum(runs[i][field]*runs[i]["frames"] for i in order)/counts
        result[label] = dict(frames=counts, resolvedFrames=sum(runs[i]["resolvedFrames"] for i in order),
                             rasterMs=average("raster"), resolveMs=average("resolve"),
                             opaqueMs=average("raster")+average("resolve"))
    return result


def main_street_timings(root):
    """Means on the same four 480-interval strips used for the submission rates."""
    result = {}
    for height in map(str, SIZES):
        rows = []
        for folder in ("matrix", "recheck"):
            for index in range(4):
                path = root/folder/"street"/height/str(index)
                data = read(path/"timing.json")
                events = read(path/"timing.json.cpu.trace.json")["traceEvents"]
                profile = read(path/"profile.json")
                warm = data["mode"]["warmupFrames"]
                n = profile["frames"] - warm
                parts = ("BuildRenderGraph", "Prepare.FinishGI", "Prepare.JoinProbeSchedule",
                         "Prepare.FinishFeedback", "Prepare.RasterRanges", "ExecuteRenderGraph")
                samples = [r for r in data["renderFeatures"]["frames"] if r["frame"] > warm]
                require(len(samples) == n, "Need one feature sample per interval")
                values = {k: sum(e["dur"] for e in events if e["name"] == k and e["args"]["frame"] > warm)
                          / (1000*n) for k in parts}
                values.update(gpu=profile["timing"]["gpuFrame"]["meanMs"],
                              feedback=mean(r["virtualResources"]["feedbackProcessMilliseconds"] for r in samples),
                              shadowRejectedTriangles=mean(r["rasterRanges"]["shadowRejectedTriangles"] for r in samples),
                              cameraRejectedTriangles=mean(r["rasterRanges"]["cameraRejectedTriangles"] for r in samples))
                for name in ("SwapChainSceneBasePass", "VirtualShadow.RenderPages", "LocalShadow.RenderFaces"):
                    values[name] = profile["gpuPasses"][name]["meanMs"]
                values["surfaceResolve"] = profile["gpuPasses"].get(
                    "SwapChainSceneBasePass.SurfaceLighting", {}).get("meanMs", 0)
                values["opaque"] = values["SwapChainSceneBasePass"] + values["surfaceResolve"]
                rows.append(values)
        result[height] = {k: [mean(rows[i][k] for i in order) for order in ((0,3,4,7), (1,2,5,6))]
                          for k in rows[0]}
    return result


def check_queue_replay(root, stage, extremes):
    """Only accept supplemental data from the same player, route and frame window."""
    from SourceArt.NativeResolution.QueueReplay import inspect, telemetry

    work = root/"hitch"
    paths = extremes["district"]["2160"]
    source = max(paths, key=lambda v: v["worstInterval"]["intervalMs"])
    data = read(work/"replay.json")
    frame, radius = data["frame"], data["radius"]
    require(data["separateFromPrimary"] and data["manifest"] == digest(stage/"Manifest.json")
            and data["original"] == inspect(root/source["path"], frame, radius)
            and frame == source["worstInterval"]["frame"], "Hitch source mismatch")
    require(len(data["samples"]) >= 2, "Missing telemetry repeats")
    for i, row in enumerate(data["samples"]):
        path = work/str(i)
        player = read(path/"profile.json")
        sample = row["telemetry"]
        require(player["manifest"] == data["manifest"] and player["exe"] == digest(stage/"AntRuntime.exe")
                and player["route"] == data["original"]["route"] and player["resolution"] == "3840x2160"
                and player["hidden"] and not player["waitRegions"] and player["frames"] == data["original"]["frames"]
                and inspect(path, frame, radius) == {k: v for k, v in row.items() if k != "telemetry"}
                and telemetry(work/f"gpu-{i}.csv", row, sample["startClock"], sample["endClock"]) == sample,
                "Invalid telemetry or replay trace")
    return dict(source=source["path"], frame=frame, radius=radius, independent=True, digest=digest(work/"replay.json"),
                windows=[dict(peakMs=row["windowMaxMs"], gpuPeakMs=row["windowMaxGpuMs"],
                              routeMaxMs=row["worstInterval"]["intervalMs"], telemetry=row["telemetry"])
                         for row in data["samples"]])


def generate(root, baseline, installed, output, revision):
    q = root/"checked"
    stage = root/"delivery/PortableStage"
    products, change = packages(baseline, stage, q, revision)
    require(root.name == f"r{revision}" and baseline.parent.parent.name == f"r{revision-1}",
            "Revision and release directories disagree")
    current = products["PortableStage"]["manifest"]
    pair = [change["previousManifest"], current]
    report = dict(version=f"R{revision}", baseline=f"R{revision-1}", packages=products, content=change, installedVerified=installed,
                  measurement=dict(api="D3D12", hidden=True, uncapped=True, warmupFrames=120, order="ABBA",
                                   clock="wall time between Present returns, not display scan-out",
                                   rate="pooled intervals divided by elapsed time",
                                   percentiles="mean of two run quantiles", slowFrames="sum of both runs",
                                   targetMs=20, streetWaitRegions=True, districtWaitRegions=False))
    page = dict(id=current, assets=change["assets"])
    compare_routes(root/"matrix", pair, report, page)
    if revision >= 28:
        extra, plot = {}, {}
        compare_routes(root/"recheck", pair, extra, plot)
        for key in ("quality", "adapter", "driver"):
            require(extra[key] == report[key], f"Inconsistent repeat {key}")
        report["repeat"] = {name: extra[name] for name in ("street", "district")}
        page["repeat"] = {name: plot[name] for name in ("street", "district")}
        page["combined"] = report["combined"] = {}
        report["measurement"].update(groups=2, runsPerVersion=4, totalRuns=48,
                                     quantileAggregation="unweighted mean of four per-run percentiles")
        for route in ("street", "district"):
            combined = report["combined"][route] = {}
            for h in map(str, SIZES):
                first = report[route][h]
                repeated = extra[route][h]
                require(first["routeSHA256"] == repeated["routeSHA256"], "Different repeat route")
                entry = combined[h] = dict(resolution=first["resolution"])
                if revision >= 31:
                    entry["opaqueMean"] = opaque_costs(root, route, h, revision)
                # Include all intervals across both groups, including the slowest frames.
                samples = [read(root/folder/route/h/"summary.json")["runs"]
                           for folder in ("matrix", "recheck")]
                for k, indices in (("before", (0, 3)), ("after", (1, 2))):
                    stats = group([r[i] for r in samples for i in indices])
                    stats["allP95Within20Ms"] = stats.pop("bothP95Within20Ms")
                    entry[k] = stats
                for category in ("cpu", "gpuPasses"):
                    left, right = first[category], repeated[category]
                    entry[category] = {name: [mean(pair) for pair in zip(left[name],right[name],strict=True)]
                                       for name in sorted(left.keys() & right.keys())}
    audit_images(root, pair, report, page)
    report.update(evidence(q, products, installed))
    if revision >= 28:
        require(all(r["before"]["submissionsPerSecond"] is not None for r in report["district"].values()),
                "Expected both releases to record complete interval means")
        log = (root/"test/joined/output.log").read_text(encoding="utf-8", errors="replace")
        proof = [json.loads(line.split("DiffuseGIRayScheduleProof ")[1]) for line in log.splitlines()
                 if "DiffuseGIRayScheduleProof {" in line]
        require(len(proof) == 1 and proof[0]["rayResults"] and proof[0]["secondaryRayResults"],
                "Missing GPU trace and reduction proof")
        report["giRayProof"] = proof[0]
        controls = read(q/"controls.json")
        require(controls["exe"] == products["PortableStage"]["player"] and
                controls["shader"] == products["PortableStage"]["shaders"] and
                set(controls["cases"]) == {"depth", "lights"}, "Unverified depth or light-grid controls")
        report["controls"] = controls
        lamps = read(q/"lamps.json")
        require(lamps["player"] == products["PortableStage"]["player"] and
                lamps["shaders"] == products["PortableStage"]["shaders"] and
                all(not r["textureMissingPages"] and r["direct"] == r["gi"]
                    for r in lamps["stats"].values()), "Incomplete light-grid recheck")
        report["cinemaRecheck"] = lamps
        report["regionTransitions"] = check_crossing(root, baseline, stage, revision)
        if revision >= 31:
            from SourceArt.NativeResolution.SurfaceControl import verify_capture
            control = read(q/"forward.json")
            require(control["before"] == control["after"] == current and
                    control["exe"] == products["PortableStage"]["player"] and
                    control["shaders"] == products["PortableStage"]["shaders"] and
                    control["forward"] == verify_capture(stage, root/"forward-only", False) and
                    control["deferred"] == verify_capture(stage, root/"settled/new/2160/day", True) and
                    control["forward"]["route"] == control["deferred"]["route"] and
                    set(control["photos"]) == set(VIEWS), "Different forward and deferred capture sets")
            report["surfaceControl"] = control
            telemetry = verify_telemetry(root, revision >= 32)
            if telemetry:
                page["telemetry"] = report["telemetry"] = telemetry
                write_json(q/"adapter.json", telemetry)
            page["surfaceControl"] = dict(**{k: control[k] for k in ("forward", "deferred")},
                                          peak=max(v["meanAbs8bit"] for v in control["photos"].values()))
        if revision >= 32:
            from SourceArt.NativeResolution.Cadence import review
            from SourceArt.NativeResolution.RoundTrip import check, slowest_views
            require(telemetry, "Missing adapter data")
            page["stability"] = report["stability"] = review(root, baseline, stage, report, log)
            trips = check(stage, root/"trips")
            require(trips == read(root/"trips/summary.json") and
                    (trips["adapter"], trips["driver"]) == (report["adapter"], report["driver"]) and
                    trips["settings"] == report["stability"]["paced"]["settings"], "4K round trip changed")
            trips["windows"] = slowest_views(root/"trips", trips["trips"])
            report["stability"]["roundTrip"] = trips
            from SourceArt.NativeResolution.DistrictRepeat import verify_replays
            report["streamingReplays"] = verify_replays(root, stage)
            if (root/"return-leg/result.json").is_file():
                from SourceArt.NativeResolution.ReturnLeg import compare
                costs = compare(baseline, stage, root)
                require(costs == read(root/"return-leg/result.json"), "Reverse-route GPU costs changed")
                report["returnLeg"] = costs
            write_json(q/"cadence.json", report["stability"])
        if revision == 29:
            report["diagnosticReplay"] = review_replay(root, baseline, stage)
            page["replay"] = report["diagnosticReplay"]
        if revision >= 30:
            from SourceArt.NativeResolution.FrameExtremes import review_extremes
            posed = [json.loads(line.split("PosedRangeProof ")[1]) for line in log.splitlines()
                     if "PosedRangeProof {" in line]
            require(posed == [{"rejected": 8192, "matchingViews": 3}], "Missing joint visibility proof")
            report["posedRangeProof"] = posed[0]
            report["streetMeanCosts"] = main_street_timings(root)
            page["extremes"] = report["extremes"] = review_extremes(root)
            write_json(q/"extremes.json", report["extremes"])
            if (root/"hitch/replay.json").is_file():
                page["queueReplay"] = report["queueReplay"] = check_queue_replay(root, stage, report["extremes"])
        if revision >= 29:
            transitions = report["regionTransitions"]
            trial = transitions["releaseControl"]
            page["lifetime"] = dict(before=transitions["finalBuilds"]["samples"][0]["diagnostics"],
                                    after=transitions["finalBuilds"]["samples"][1]["diagnostics"],
                                    inline=trial["inline"], worker=trial["worker"])
        report["baselineReadbacks"] = "retained native captures from prior verified release"
    report["verification"] = "passed"
    write_json(q/"results.json", report)
    if output:
        write_json(output, report)
    template = (HERE/"Review.html").read_text(encoding="utf-8")
    template = (template.replace("{{BEFORE}}", report["baseline"]).replace("{{AFTER}}", report["version"])
                .replace("{{PREVIOUS_PATH}}", report["baseline"].lower()))
    token = "/*NATIVE_DATA*/null"
    require(template.count(token) == 1, "Invalid HTML template")
    embedded = json.dumps(page, ensure_ascii=False, allow_nan=False, separators=(",",":")).replace("<", r"\u003c")
    (q/"index.html").write_text(template.replace(token, embedded), encoding="utf-8")
    for name in ("street", "district"):
        for h, row in report.get("combined", report)[name].items():
            v = row["after"]
            print(name, h, v["submissionsPerSecond"], v["p95Ms"], v["over50ms"])
    print("Verified", current, "installed", installed)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--work", type=Path, required=True)
    p.add_argument("--before", type=Path, required=True)
    p.add_argument("--revision", type=int, default=27, choices=(27, 28, 29, 30, 31, 32))
    p.add_argument("--installed", action="store_true")
    p.add_argument("--output", type=Path)
    options = p.parse_args()
    generate(options.work.resolve(strict=True), options.before.resolve(strict=True), options.installed, options.output, options.revision)
