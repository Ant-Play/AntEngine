"""Measure consecutive D3D12 frames of the same cinema facade and forecourt."""

import argparse
import json
import math
from pathlib import Path

import numpy as np

from PrepareArt import digest, environment, run, write_json
from TownLayout import route_key
from TownRoutes import VIEWPOINTS
from VerifyTown import path_for, ppm, runtime_result


SEGMENTS = {
    "arrival": range(2, 15),
    "fixed": range(137, 149),
    "fixedGround": range(265, 275),
    "dolly": range(281, 305),
}
WALLS = {"cinemaWall": (440, 462, 508, 755), "doorWall": (1290, 605, 1360, 765),
         "entrance": (600, 875, 1370, 925)}
GROUND = {"forecourt": (80, 430, 1770, 1010)}
BANK = {"bankPartyWall": (1023, 720, 1040, 810), "ceramicEdge": (1092, 680, 1105, 750),
        "brickControl": (750, 365, 764, 470)}
# Keep the wall sample to the right of the manager's animated walking route.
FOYER = {"foyerFloor": (1140, 755, 1670, 973), "lobbyWall": (1140, 190, 1460, 365)}


def camera_keys():
    facade = VIEWPOINTS["cinema"]
    paving = ((2.1, -9.4, 1.66), (-2.0, -11.9, .018))
    end = tuple((x + .024, y, z) for x, y, z in paving)
    return [route_key(1, *facade), route_key(156, *facade), route_key(157, *paving),
            route_key(280, *paving), route_key(304, *end), route_key(320, *end)]


def player_camera(frame, position, yaw_degrees, pitch_degrees):
    # Player logs use engine axes. route_key accepts Blender axes.
    x, y, z = position
    yaw, pitch = math.radians(yaw_degrees), math.radians(pitch_degrees)
    target = (y + math.sin(yaw) * math.cos(pitch), x + math.cos(yaw) * math.cos(pitch), z + math.sin(pitch))
    return dict(route_key(frame, (y, x, z), target), FovY=62)


def bank_camera_keys():
    # Heading and pitch were fitted to the three upstairs windows.
    def view(frame, offset=0.0, turn=0.0):
        return player_camera(frame, (-5.36625186, 5.36570013 + offset, 1.47625156),
                             166.89840143489843 + turn, 16.719372693825697)
    return [view(1), view(144), view(164, .0006, .004), view(184), view(192)]


def foyer_camera_keys():
    # Opposite sides of the former eight-light cutoff on the recorded walk into Orpheum.
    a = (-12.27910608572495, -1.433910900065486, 1.6175998216217007)
    b = (-12.279511811306788, -1.4342031020873274, 1.6175976466102906)
    yaw, pitch = -155.04736725145244, -11.217962023479894
    poses = [(1, a, yaw), (210, a, yaw), (211, b, yaw), (360, b, yaw), (361, a, yaw),
             (510, a, yaw), (511, a, yaw + 23), (535, a, yaw + 23), (536, a, yaw), (550, a, yaw)]
    return [player_camera(frame, pos, angle, pitch) for frame, pos, angle in poses]


def check_foyer_lights(directory):
    trace = json.loads((directory / "timings.json").read_text(encoding="utf-8"))
    frames = {f["frame"]: f for f in trace["renderFeatures"]["frames"]}
    first = frames[210]["localLights"]
    if first["activeAuthored"] <= 8:
        raise RuntimeError("This path must exercise more than eight authored local lights")
    for index in (210, 211, 360, 361, 510, 511, 536):
        row = frames[index]
        local, gi = row["localLights"], row["gi"]
        if (local["activeAuthored"] != first["activeAuthored"] or local["directSubmitted"] != local["activeAuthored"] or
                local["directMembershipDigest"] != first["directMembershipDigest"] or
                gi["localLightCount"] != local["activeAuthored"] or gi["localLightInvalidatedProbes"] != 0):
            raise RuntimeError(f"View movement changed effective illumination at frame {index}: {local}, {gi}")


def measure(directory, frames, regions, final_frame=320, *, resolution=(1920, 1080)):
    means = {name: [] for name in regions}
    affected = {name: [] for name in regions}
    peak_signal = {}
    previous = None
    for frame in frames:
        width, height, data = ppm(path_for(directory, frame, final_frame), allow_uniform=True)
        if (width, height) != tuple(resolution):
            raise ValueError(f"Temporal comparison expected {resolution}, got {width}x{height}")
        pixels = np.frombuffer(data, np.uint8).reshape(height, width, 3)
        if previous is None:
            for name, (left, top, right, bottom) in regions.items():
                patch = pixels[top:bottom, left:right]
                peak_signal[name] = float(patch.mean(axis=(0, 1)).max())
        if previous is not None:
            for name, (left, top, right, bottom) in regions.items():
                delta = np.abs(pixels[top:bottom, left:right].astype(np.int16) - previous[top:bottom, left:right])
                means[name].append(float(delta.mean()))
                affected[name].append(float(np.mean(delta.max(axis=2) > 8)))
        previous = pixels
    return {name: {"meanAbs8bit": float(np.mean(means[name])),
                   "p95PairMean8bit": float(np.percentile(means[name], 95)),
                   "peakOver8Fraction": max(affected[name]),
                   "firstFrameBrightestChannelMean": peak_signal[name]} for name in regions}


def check_bank_shadow(directory, segments, final_frame):
    # All three wall patches can be in full shade. Only a patch containing
    # both direct light and shade can also catch a jumping shadow boundary.
    left, top, right, bottom = 1160, 96, 1570, 460
    proof = {"bounds": [left, top, right, bottom], "segments": {}}
    for name, (indices, _) in segments.items():
        previous = None
        changes, dark, lit = [], [], []
        for index in indices:
            width, height, data = ppm(path_for(directory, index, final_frame), allow_uniform=True)
            if (width, height) != (1920, 1080):
                raise ValueError("Canopy measurement requires 1080p")
            box = np.frombuffer(data, np.uint8).reshape(height, width, 3)[top:bottom, left:right]
            dark.append(float(np.mean(box.max(axis=2) < 24)))
            lit.append(float(np.mean(box.min(axis=2) > 232)))
            if previous is not None:
                delta = np.abs(box.astype(np.int16) - previous)
                changes.append(float(np.mean(delta.max(axis=2) > 8)))
            previous = box.copy()
        row = {"frames": list(indices), "minLit": min(lit), "minShade": min(dark), "peakOver8Fraction": max(changes)}
        proof["segments"][name] = row
        if min(row["minLit"], row["minShade"]) < .05 or row["peakOver8Fraction"] > .01:
            raise RuntimeError(f"Canopy shadow coverage or stability failed during {name}: {row}")
    return proof


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--subject", choices=("cinema", "bank", "foyer-lights"), default="cinema")
    parser.add_argument("--views", nargs="+", choices=("lit", "shadow", "gi"), default=["lit", "shadow", "gi"])
    parser.add_argument("--visible", action="store_true", help="Deprecated. Automated captures always use a hidden window.")
    parser.add_argument("--aa-off", action="store_true", help="Measure the same content without spatial antialiasing")
    parser.add_argument("--check-fixed", action="store_true", help="Check brightness and continuity across the subject's camera samples")
    args = parser.parse_args()
    stage, work = args.stage.resolve(strict=True), args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    route = work / "cameras.json"
    if args.subject == "bank":
        keys = bank_camera_keys()
        samples = {"fixed": (range(125, 145), BANK), "driftForward": (range(151, 165), BANK),
                   "driftBack": (range(174, 185), BANK)}
        checks = {name: ("bankPartyWall", "ceramicEdge") for name in samples}
    elif args.subject == "foyer-lights":
        keys = foyer_camera_keys()
        samples = {"crossing": (range(209, 214), FOYER), "return": (range(359, 364), FOYER)}
        checks = {name: ("foyerFloor", "lobbyWall") for name in samples}
    else:
        keys = camera_keys()
        samples = {name: (interval, GROUND if name in ("fixedGround", "dolly") else WALLS)
                   for name, interval in SEGMENTS.items()}
        checks = {"fixed": ("doorWall", "entrance")}
    write_json(route, {"Version": 1, "Keys": keys})
    final_frame = keys[-1]["Frame"]
    frames = sorted({frame for interval, _ in samples.values() for frame in interval} | {final_frame})
    regions = {key: bounds for _, boxes in samples.values() for key, bounds in boxes.items()}
    for view in args.views:
        directory = work / view
        directory.mkdir(exist_ok=True)
        cmd = [stage / "AntRuntime.exe", "--rhi=d3d12", "--render-hz=60", "--resolution=1920x1080", f"--frames={final_frame}",
               "--wait-regions", "--photo-mode", "--region-route=" + str(route), "--save=" + str(directory / "slot.json"),
               "--frame-capture=" + str(directory / "town.ppm"), "--capture-frames=" + ",".join(map(str, frames)),
               "--timings=" + str(directory / "timings.json")]
        cmd.extend(("--render-hidden", "--log=" + str(directory / "engine.log")))
        if view != "lit":
            cmd.append("--lighting-view=" + view)
        if args.aa_off:
            cmd.append("--aa=off")
        log = directory / "runtime.log"
        run(cmd, log, directory, environment(work))
        receipt = runtime_result(log)
        if not receipt["success"] or receipt["presented"] != final_frame:
            raise RuntimeError(f"Incomplete {view} frame sequence")
        results = {name: measure(directory, selected, boxes, final_frame) for name, (selected, boxes) in samples.items()}
        write_json(directory / "measurements.json", {"stageManifest": digest(stage / "Manifest.json"),
                   "exe": digest(stage / "AntRuntime.exe"), "route": digest(route), "view": view,
                   "aaOff": args.aa_off, "subject": args.subject, "segments": results, "frames": frames, "rois": regions})
        if args.check_fixed and args.subject == "bank" and view == "shadow":
            proof = check_bank_shadow(directory, samples, final_frame)
            write_json(directory / "canopy.json", dict(proof, stageManifest=digest(stage / "Manifest.json"),
                                                       route=digest(route), exe=digest(stage / "AntRuntime.exe")))
        if args.check_fixed and view in ("gi", "lit"):
            if args.subject == "foyer-lights":
                check_foyer_lights(directory)
            for section, names in checks.items():
                for name in names:
                    patch = results[section][name]
                    if patch["peakOver8Fraction"] > 0.01 or patch["firstFrameBrightestChannelMean"] < 2.0:
                        raise RuntimeError(f"{view} {section} {name} failed the brightness and continuity check: {patch}")
        print(f"{view}: {len(frames)} native frames measured", flush=True)


if __name__ == "__main__":
    main()
