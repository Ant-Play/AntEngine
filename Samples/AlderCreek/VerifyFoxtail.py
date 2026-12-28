"""Record matched native frames, active renderer features and resident animation evidence.

Run against an intact AntRuntime package. The measurement has its own save slot.
Only standard Python modules and the Alder Creek authoring utilities are needed.
"""
import argparse
import json
import math
from pathlib import Path

from CaptureStreet import CAMERAS
from PrepareArt import digest, environment, run, write_json
from TownLayout import route_key
from VerifyTown import inspect_cameras, ppm, runtime_result

SCENES = ("coffee", "parked", "arrival", "garden")
PEOPLE = ("nora", "june", "tess")
CHANGES = {
    "control": {},
    "camera": {"PhotographicCamera": False},
    "near": {"ScreenDiffuseStrength": 0},
    "radius": {"LocalShadowSourceRadius": 0},
    "wind": {"FoliageWind": 0},
    "ssr": {"ScreenReflections": False},
    "taa": {"TemporalAA": False},
    "probes": {"DiffuseGI": False},
    "lamps": {"LocalShadowResolution": 0},
    "portraits": {},
    "diffusion": {"SkinDiffusionMillimeters": 0},
    "focus": {"CameraFocusMeters": .795, "CameraFNumber": 2.8},
    "acting": {},
    "details": {},
}


def read(path):
    return json.loads(path.read_bytes())


def cameras(stage, work, study):
    if study in ("portraits", "diffusion", "focus", "acting"):
        shots = list(PEOPLE)
        if study == "acting":
            shots = [person + "-action" for person in shots]
        route, times = inspect_cameras(work, shots, 138, stage)
        data = read(route)
        if study != "acting":
            for key in data["Keys"]:
                subject = key["Subject"]
                subject["EyeOffset"] = [-.91, .126, subject["FocusOffset"][2] + .015]
                subject["FocusOffset"][2] -= .027
                key["FovY"] = 23
        else:
            # A full action cycle distinguishes a raised camera from the neutral grip.
            plans = read(stage / "Game/Tours/Subjects.json")["Shots"]
            times = {}
            prior = 0
            for i, name in enumerate(shots):
                clock = plans[name]["Schedule"]
                t = prior / 60 + .7
                t += (clock["From"] + .5 - (t + clock["Offset"])) % clock["Period"]
                peak = round(t * 60)
                for j, frame in enumerate((prior + 1, peak + 45)):
                    data["Keys"][2 * i + j]["Frame"] = frame
                for tag, dt in (("early", -30), ("peak", 0), ("late", 45)):
                    times[name + "-" + tag] = peak + dt
                prior = peak + 45
        write_json(route, data)
        return route, times

    keys, times = [], {}
    views = read(CAMERAS)["views"]
    names = SCENES
    if study == "details":
        views = {
            "standard": dict(eye=[-1.926,-3.685,1.279],target=[-1.393,-2.48,.878],fovy=40),
            "meter": dict(eye=[-4.303,-3.453,1.438],target=[-3.798,-2.64,1.169],fovy=42),
            "axle": dict(eye=[-1.28,-6.081,.507],target=[-.918,-4.964,.329],fovy=43),
            "sash": dict(eye=[1.219,-3.61,2.114],target=[-.431,0,4.687],fovy=47),
            "lamp": dict(eye=[-2.976,-5.002,.637],target=[-1.981,-4.512,.473],fovy=44),
        }
        names = tuple(views)
    for i, name in enumerate(names):
        v = views[name]
        for frame in (140*i+1, 140*(i+1)):
            keys.append(dict(route_key(frame, v["eye"], v["target"]), FovY=v["fovy"]))
        times[name] = keys[-1]["Frame"]
    path = work / "cameras.json"
    write_json(path, dict(Version=1, Keys=keys))
    return path, times


def verify_features(samples, policy):
    if not samples or not any(row["temporal"]["validHistory"] for row in samples):
        raise ValueError("No published frame history")
    warm = [row for row in samples if row["temporal"]["validHistory"]]
    for key, option in (("enabled", "TemporalAA"), ("photographicCamera", "PhotographicCamera"),
                        ("screenReflections", "ScreenReflections")):
        if any(row["temporal"][key] != policy[option] for row in warm):
            raise ValueError("Incorrect active setting " + option)
    for key, option in (("localSourceRadius", "LocalShadowSourceRadius"),
                        ("foliageWindMeters", "FoliageWind"), ("focusMeters", "CameraFocusMeters")):
        expected = 0 if key == "localSourceRadius" and not policy["LocalShadowResolution"] else policy[option]
        if not math.isclose(max(row["temporal"][key] for row in warm), expected, abs_tol=1.e-5):
            raise ValueError("Incorrect value " + option)
    if any(row["temporal"]["skinDiffusion"] != (policy["SkinDiffusionMillimeters"] > 0) for row in warm):
        raise ValueError("Unexpected skin diffusion state")
    strength = policy["ScreenDiffuseStrength"] if policy["DiffuseGI"] else 0
    if not math.isclose(max(row["screenOcclusion"]["screenDiffuseStrength"] for row in warm), strength, abs_tol=1.e-5):
        raise ValueError("Incorrect near diffuse state")
    if any(row["screenOcclusion"]["screenDiffuseStrength"] and not row["temporal"]["validHistory"] for row in samples):
        raise ValueError("History read after a camera cut")
    if not policy["LocalShadowResolution"] and any(row["localShadows"]["bytes"] for row in warm):
        raise ValueError("Shadow atlas allocated with local shadows disabled")
    if bool(max(row["localShadows"]["lights"] for row in warm)) != bool(policy["LocalShadowResolution"]):
        raise ValueError("Incorrect lamp shadow state")


def capture(stage, dest, study, preset, legacy):
    dest.mkdir(parents=True, exist_ok=True)
    if (dest / "shots.json").exists():
        raise FileExistsError(f"Existing completed study at {dest}")
    route, times = cameras(stage, dest, study)
    runtime = stage / "AntRuntime.exe"
    last = max(times.values())
    policy = read(stage / "Game/rendering.json")
    args = [runtime, "--rhi=d3d12", "--render-hidden", "--photo-mode", "--wait-regions",
            "--render-hz=60", "--pace-render", "--resolution=1920x1080", f"--frames={last}",
            "--lighting-preset="+preset, "--region-route="+str(route),
            "--frame-capture="+str(dest / "frame.ppm"), "--capture-frames="+",".join(map(str,times.values())),
            "--timings="+str(dest / "timing.json"), "--log="+str(dest / "engine.log"),
            "--save="+str(dest / "inspection.save.json")]
    if CHANGES[study]:
        if legacy:
            raise ValueError("The previous player can only supply unmodified controls")
        policy.update(CHANGES[study])
        write_json(dest / "policy.json", policy)
        args.append("--render-overrides="+str(dest / "policy.json"))
    run(args, dest / "console.log", dest, environment(dest))
    result = runtime_result(dest / "console.log")
    trace = read(dest / "timing.json")
    if not result["success"] or result["presented"] != last or not trace["success"]:
        raise ValueError(f"Incomplete {study} capture")
    samples = trace["renderFeatures"]["frames"]
    if not legacy:
        verify_features(samples, policy)
    subjects = read(stage / "Game/Tours/Subjects.json")["Shots"]
    events = [event for event in result["gameplay"]["events"] if event["name"]=="ResidentActivity"]
    images, observed = {}, {}
    for name, tick in times.items():
        p = dest / ("frame.ppm" if tick == last else f"frame-{tick}.ppm")
        width, height, _ = ppm(p)
        if (width,height)!=(1920,1080):
            raise ValueError("Unexpected native frame dimensions")
        images[name] = dict(file=p.name, sha256=digest(p), frame=tick)
        person = name.split("-")[0]
        if person in PEOPLE:
            subject = subjects[person]
            actor = subject["Subject"]["Actor"]
            matches = [e for e in events if e.get("subject")==actor and e["step"]<=tick]
            clip = json.loads(matches[-1]["value"])["clip"] if matches else None
            required = subjects[person+"-action" if study=="acting" else person]["Schedule"]["Clip"]
            if clip != required:
                raise ValueError(f"{name} at {tick}: expected {required}, saw {clip}")
            observed[name] = clip
    write_json(dest / "shots.json", dict(manifest=digest(stage / "Manifest.json"), exe=digest(runtime),
        route=digest(route), preset=preset, study=study, frames=last, images=images, clips=observed,
        overrides=CHANGES[study], featuresChecked=not legacy, sampleCount=len(samples)))
    print(study, last, observed, flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage", type=Path, required=True)
    p.add_argument("--work", type=Path, required=True)
    p.add_argument("--studies", nargs="+", choices=CHANGES, default=list(CHANGES))
    p.add_argument("--preset", choices=("afternoon","blue-hour"), default="afternoon")
    p.add_argument("--legacy", action="store_true", help="Use the previous executable for unmodified baseline views")
    args = p.parse_args()
    for study in args.studies:
        capture(args.stage.resolve(strict=True), args.work.resolve()/study, study, args.preset, args.legacy)
