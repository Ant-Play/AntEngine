"""Capture fixed D3D12 views and report the virtual geometry and texture work actually observed."""
import argparse
import json
from pathlib import Path
import statistics

from PrepareArt import digest, environment, run, write_json
from TownLayout import route_key
from TownRoutes import VIEWPOINTS
from VerifyTown import path_for, runtime_result


STREET_VIEWS = {
    "arrival": ((3.30, -11.85, 1.625), (14, 0, 2.10)),
    "main": ((2.8, -9.95, 1.64), (-12, -4.6, 1.94)),
    "east": ((5.6, -6.7, 1.63), (24, -6.2, 2.25)),
    "diner": VIEWPOINTS["diner"],
    "redbird": ((10.1, -5.5, 1.62), (11.75, 1, 1.8)),
    "counter": VIEWPOINTS["counter"],
    "coffee": ((14.7, 1.0, 1.65), (17.6, 4.55, 1.43)),
    "lobby": VIEWPOINTS["lobby"],
    "cinema": VIEWPOINTS["cinema"],
    "print": ((-2.1, -7.1, 1.6), (-10.3, .4, 2.4)),
    "square": ((-4.8, -5.58, 1.6), (1, -1., 1.95)),
    "dusk": ((14.35, -2.8, 1.59), (5., -12.1, 2.0)),
    "hill": VIEWPOINTS["hill"],
    "alley": VIEWPOINTS["alley"],
    "overlook": VIEWPOINTS["overlook"],
}


COACH_VIEWS = {
    "pear": ((.49,-7.24,1.44),(.44,-4.08,.714)),
    "nose": ((-2.97,-6.43,1.21),(-.15,-4.08,.591)),
    "rear": ((3.77,-6.32,1.174),(.99,-4.08,.735)),
    "cabin": ((-.145,-5.592,1.47),(-.316,-4.057,.941)),
    "wheel": ((-.87,-5.97,.50),(-.974,-4.99,.238)),
    "delivery": ((21.866,-6.243,1.31),(18.921,-8.85,.792)),
    "plate": ((-2.98,-4.825,.708),(-1.873,-4.461,.563)),
    "walk": ((2.07,-2.13,.836),(3.24,-1.27,.049)),
    "block": ((-4.12,-10.97,1.6),(12,0,2.79)),
    "ramp": ((7.419,-6.73,.93),(8.76,-2.14,.026)),
}


def observations(study):
    if study == "coach":
        return [(name,*pair) for name,pair in (COACH_VIEWS | STREET_VIEWS).items()]
    if study == "relief":
        contact = ((-.451,-5.477,.151),(-.013,-5.699,-.131))
        return [
            ("overview", (3.2,-9.43,3.7),(.85,-4.47,.27)),
            ("contact", *contact),
            ("print-wall",(-5.889,1.56,1.44),(-7.1,2.14,1.495)),
            ("pavement",(12.445,-1.81,.45),(12.349,-1.547,.021)),
            ("reverse", *STREET_VIEWS["main"]),
            ("return", *contact),
        ]
    if study in ("street", "storefronts"):
        names = STREET_VIEWS if study == "street" else ("arrival", "main", "redbird", "coffee", "lobby", "cinema", "square")
        return [(name, *STREET_VIEWS[name]) for name in names]
    if study == "indirect":
        return [(name, *VIEWPOINTS[name]) for name in ("lobby", "counter", "dedication-street")]
    if study == "town":
        names = ("dedication-street", "dedication", "dedication-oblique", "marquee-crest", "diner", "lobby", "counter")
        return [(name, *VIEWPOINTS[name]) for name in names]
    target = (5.26, -12.38, 1.455)
    return [
        ("far", (5.26, 19.62, 1.455), target),
        ("front", *VIEWPOINTS["dedication"]),
        ("macro", (5.28, -11.86, 1.53), (5.38, -12.39, 1.52)),
        ("away", (5.26, -10.73, 1.62), (5.26, -5.0, 1.62)),
        ("return", *VIEWPOINTS["dedication"]),
        ("distant", (5.26, 83.62, 1.455), target),
    ]


def shot_stats(rows):
    virtual = [row["virtualResources"] for row in rows]
    fields = ("geometryInputClusters", "geometryCandidateClusters", "geometrySelectedGroups",
              "geometryGroupTriangles", "geometrySelectedTriangles", "geometryFeedbackBytes",
              "geometryWantedPages", "geometryAdmittedPages", "geometryFallbackClusters",
              "geometryResidentPages", "textureResidentPages", "textureFeedbackPages", "textureMissingPages")
    result = {key: statistics.median(v[key] for v in virtual) for key in fields if key in virtual[0]}
    for field in ("textureFeedbackPagesByMip", "textureMissingPagesByMip", "geometrySelectedLodTriangles"):
        if field in virtual[0]:
            result[field] = [statistics.median(values) for values in zip(*(v[field] for v in virtual), strict=True)]
    result["feedbackFrameRange"] = [virtual[0]["feedbackFrame"], virtual[-1]["feedbackFrame"]]
    for name in ("visiblePrimitives", "surfaceDrawCalls", "nonVirtualSurfaceTriangles"):
        if name in rows[0]:
            result[name] = statistics.median(row[name] for row in rows)
    result["localVideoMemoryBytes"] = max((row["dxgiLocalBytes"] for row in rows if row["dxgiLocalBytes"] is not None),
                                         default=None)
    return result


def capture(stage, work, study, view, resolution, hold, overrides=None, preset=None):
    stage = stage.resolve(strict=True)
    work = work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    positions = observations(study)
    keys = []
    for i, (name, eye, target) in enumerate(positions):
        fov = 53
        if study in ("street", "storefronts", "coach"):
            fov = 62 if name == "arrival" else 55
        for frame in (i * hold + 1, (i + 1) * hold):
            keys.append(dict(route_key(frame, eye, target), FovY=fov))
    frames = [k["Frame"] for k in keys[1::2]]
    route = work / "cameras.json"
    write_json(route, {"Version": 1, "Keys": keys})
    args = [stage / "AntRuntime.exe", "--rhi=d3d12", "--render-hidden", "--wait-regions", "--photo-mode",
            "--render-hz=60", "--pace-render", "--resolution=" + resolution, "--lighting-view=" + view,
            "--frames=" + str(frames[-1]), "--region-route=" + str(route), "--timings=" + str(work / "timings.json"),
            "--frame-capture=" + str(work / "town.ppm"), "--capture-frames=" + ",".join(map(str, frames)),
            "--log=" + str(work / "engine.log")]
    if (stage / "Game/gameplay.json").is_file():
        args.append("--save=" + str(work / "slot.json"))
    if preset:
        args.append("--lighting-preset=" + preset)
    settings = json.loads((stage / "Game/rendering.json").read_bytes())
    if overrides:
        settings.update(overrides)
        write_json(work / "overrides.json", settings)
        args.append("--render-overrides=" + str(work / "overrides.json"))
    run(args, work / "console.log", work, environment(work))
    receipt = runtime_result(work / "console.log")
    timing = json.loads((work / "timings.json").read_bytes())
    if not receipt["success"] or receipt["presented"] != frames[-1] or not timing["success"]:
        raise RuntimeError(f"Incomplete showcase capture at {work}")
    rows = timing["renderFeatures"]["frames"]
    result = {"executableSHA256": digest(stage / "AntRuntime.exe"), "manifestSHA256": digest(stage / "Manifest.json"),
              "shaderSHA256": digest(stage / "Shaders/AntBuiltin.ashlib"), "cameraSHA256": digest(route),
              "view": view, "resolution": resolution, "presentedFrames": receipt["presented"],
              "renderOverrides": overrides or {}, "lightingPreset": preset or settings.get("DefaultPreset"), "shots": {}}
    for (name, _, _), end in zip(positions, frames, strict=True):
        image = path_for(work, end, frames[-1])
        window = [row for row in rows if end - min(24, hold // 2) < row["frame"] <= end]
        stats = shot_stats(window) if window else {}
        result["shots"][name] = {"frame": end, "image": image.name, "sha256": digest(image), **stats}
    write_json(work / "effects.json", result)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--study", choices=("town", "scale", "indirect", "street", "storefronts", "coach", "relief"), default="town")
    parser.add_argument("--lighting-preset", help="Named lighting preset in the packaged project")
    parser.add_argument("--view", choices=("lit", "normals", "shadow", "ao", "contact", "gi"), default="lit")
    parser.add_argument("--resolution", default="1920x1080")
    parser.add_argument("--hold", type=int, default=128, help="Frames at each fixed camera")
    parser.add_argument("--overrides", type=Path, help="Object with project rendering settings to override")
    options = parser.parse_args()
    if options.hold < 32:
        parser.error("--hold must allow at least 32 frames for feedback")
    overrides = json.loads(options.overrides.read_bytes()) if options.overrides else {}
    report = capture(options.stage, options.work, options.study, options.view, options.resolution, options.hold, overrides, options.lighting_preset)
    print(f"Captured {len(report['shots'])} viewpoints in {report['presentedFrames']} D3D12 frames", flush=True)
