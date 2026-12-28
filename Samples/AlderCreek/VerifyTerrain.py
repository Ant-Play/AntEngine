"""Exercise the grass drop, streamed Cedar slopes, and finite valley edges in a cooked package."""

import argparse
import json
from pathlib import Path
import subprocess

from PrepareArt import SAMPLE, background_player, hidden_process, digest, environment, write_json
from TownLayout import PERIMETER_LABEL
from TownTerrain import CEDAR_HEIGHTS, FOOTHILLS, materialize


CEDAR_SCENE = "asset://Game/Scenes/CedarHeights.antscene"
PROBES = ("field", "south", "north", "min-x", "max-x", "min-y", "max-y")


def waypoint(name, feet, region=False, **options):
    result = {"Name": name, "Feet": feet, "Radius": .12, "HeightTolerance": .15, "TimeoutSeconds": 10, **options}
    if region:
        result["RequireRegion"] = CEDAR_SCENE
    return result


def checkpoint_start(position):
    return [position[0], position[1], position[2] + .18]


def make_route(probe, fields, region):
    base, cedar = fields[FOOTHILLS], fields[CEDAR_HEIGHTS]
    ox, oy, oz = region["Origin"]

    def surface(x, y):
        patch = cedar.ground_at(x - ox, y - oy)
        permanent = base.ground_at(x, y)
        return [x, y, max(permanent, patch + oz) if patch is not None else permanent]

    if probe == "south":
        return None, [waypoint("East crossing on the south sidewalk", [-11.85, 8.5, .021]),
                      waypoint("East crossing on the roadway", [-6.52, 8.5, -.111]),
                      waypoint("North curb", [-1.24, 8.5, .021]),
                      waypoint("Public sidewalk east of Redbird", [-1.40, 20.30, .021]),
                      waypoint("Redbird east side passage", [3, 20.30, .021]),
                      waypoint("Service lane", [11.08, 20.30, .02]),
                      waypoint("Turn into the lower garden", [11.08, 17.6, .02]),
                      waypoint("Leave the service lane for grass", surface(14.5, 17.6), region=True),
                      waypoint("West garden rise", surface(20, 17.6), region=True),
                      waypoint("West slope among the hills", surface(30, 17.6), region=True)]
    if probe == "north":
        start = surface(79, 17.6)
        return checkpoint_start(start), [waypoint("North valley before Cedar loads", start, Checkpoint="restore"),
                waypoint("Cedar prefetch while still on persistent terrain", surface(64, 17.6), region=True),
                waypoint("Approach the north overlap", surface(61.5, 17.6), region=True),
                waypoint("Cross the north overlap", surface(59, 17.6), region=True),
                waypoint("North garden slope", surface(53, 17.6), region=True),
                waypoint("Return through the same overlap", surface(62, 17.6), region=True),
                waypoint("Return to the valley after Cedar unload", start)]

    axis = 0 if probe.endswith("-x") else 1
    orientation = -1 if probe.startswith("min-") else 1
    x, y, _ = base.point(0, 0) if orientation == -1 else base.point(base.width - 1, base.height - 1)
    edge = (x, y)[axis]

    def section(value):
        return (value, 0.) if axis == 0 else (0., value)

    start = surface(*section(edge - orientation * 2.0))
    near = surface(*section(edge - orientation * .75))
    outside = (*section(edge + orientation * .6), near[2])
    if base.ground_at(*outside[:2]) is not None:
        raise ValueError(f"{probe} still contains ground outside the authored edge")
    return checkpoint_start(start), [waypoint("Edge approach from the inside", near),
                                    waypoint("Attempt to cross the finite ground edge", outside)]


def execute(stage, work, path, start, gameplay, paced):
    save_path, report_path, log_path = (work / p for p in ("probe.save.json", "walk.json", "runtime.log"))
    command = [str(stage / "AntRuntime.exe"), "--rhi=null", "--gi=off", "--vt=off", "--vsm=off", "--vg=off",
               "--render-hz=60", f"--save={save_path}", f"--walk-route={path}", f"--walk-report={report_path}"]
    if paced:
        command.append("--pace-render")
    else:
        command.append("--wait-regions")
    if start:
        write_json(save_path, {"version": 4, "scene": gameplay["id"], "player": gameplay["player"], "position": start,
                               "yaw": 0, "pitch": 0, "state": {}, "regions": [], "numbers": {}, "references": {}, "instances": []})
        command.append("--resume")
    report_path.unlink(missing_ok=True)
    with log_path.open("wb") as output:
        result = subprocess.run(background_player(command), cwd=stage, env=environment(work), stdout=output,
                                stderr=subprocess.STDOUT, **hidden_process())
    return result.returncode, json.loads(report_path.read_bytes())


def verify(probe, result, report, cedar_id, released):
    rows = report["waypoints"]
    last = rows[-1]
    if released:
        if (result == 0 or report["complete"] or report["completed"] != 3 or
                last["name"] != "Grass off the sidewalk" or last["feet"][2] > -1 or last["grounded"]):
            raise RuntimeError(f"The released walk did not reproduce the grass fall: {report['error']}")
    elif probe.startswith(("min-", "max-")):
        axis = 0 if probe.endswith("-x") else 1
        direction = -1 if probe.startswith("min-") else 1
        edge = last["goalFeet"][axis] - direction * .6
        stop = direction * (edge - last["feet"][axis])
        if (result == 0 or report["complete"] or report["completed"] != 1 or not last["grounded"] or
                not last["lastBlocker"].startswith(PERIMETER_LABEL + " (") or not 0 <= stop <= .5):
            raise RuntimeError(f"Player did not stop grounded on the {probe} perimeter: {report['error']}")
    else:
        if result != 0 or not report["complete"] or not all(row["grounded"] for row in rows):
            raise RuntimeError(f"Player did not complete grounded {probe} travel: {report['error']}")
        if probe == "north" and (cedar_id in rows[0]["activeRegions"] or cedar_id in last["activeRegions"] or
                                 not all(cedar_id in row["activeRegions"] for row in rows[1:-1])):
            raise RuntimeError("Cedar activation or retirement did not match the north approach and return")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("--probe", nargs="+", choices=PROBES)
    parser.add_argument("--paced", action="store_true", help="Use real-time null rendering with normal asynchronous streaming")
    parser.add_argument("--released", action="store_true", help="Expect the original package to fail at the first grass waypoint")
    parser.add_argument("--prepare-only", action="store_true", help="Generate route files without invoking the runtime")
    args = parser.parse_args()
    stage, work = args.stage.resolve(), args.work.resolve()
    gameplay = json.loads((stage / "Game/gameplay.json").read_bytes())["scenes"][0]
    config = json.loads((stage / "Game/regions.json").read_bytes())
    region = next(row for row in config["Regions"] if row["Scene"] == CEDAR_SCENE)
    manifest = json.loads((stage / "Manifest.json").read_bytes())
    cedar_id = next(row["Id"] for row in manifest["Assets"] if row["LogicalPath"] == CEDAR_SCENE)
    fields, _ = materialize(SAMPLE / "Content", verify=True)
    results = {}
    for probe in (("field",) if args.released else args.probe or PROBES):
        directory = work / probe
        directory.mkdir(parents=True, exist_ok=True)
        if probe == "field":
            start, path = None, SAMPLE / "Acceptance/TerrainFieldWalk.json"
        else:
            start, route = make_route(probe, fields, region)
            path = directory / "route.json"
            write_json(path, {"Version": 1, "Waypoints": route})
            if start:
                write_json(directory / "start.json", {"position": start})
        if args.prepare_only:
            print(f"{probe}: {path}", flush=True)
            continue
        result, report = execute(stage, directory, path, start, gameplay, args.paced)
        verify(probe, result, report, cedar_id, args.released)
        results[probe] = {"exit": result, "completed": report["completed"], "final": report["waypoints"][-1]}
        print(f"{probe}: verified {len(report['waypoints'])} waypoint reports", flush=True)
    if results:
        write_json(work / "receipt.json", {"probes": results, "manifestSHA256": digest(stage / "Manifest.json"),
                   "executableSHA256": digest(stage / "AntRuntime.exe"), "pacedAsync": args.paced})


if __name__ == "__main__":
    main()
