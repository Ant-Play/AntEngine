"""Build the Sorting Room from an empty Ant project using documented editor commands."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess


SAMPLE = Path(__file__).resolve().parent
REPO = SAMPLE.parents[1]
CRATE = "asset://Game/Meshes/Crate.antmesh"
PARCEL = "asset://Game/Scenes/Parcel.antprefab"
TEAL = [.055, .53, .58, 1]
AMBER = [.93, .48, .10, 1]
STEEL = [.20, .26, .29, 1]
GRAPHITE = [.075, .10, .115, 1]


def write(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


class Room:
    def __init__(self, starter_actors):
        self.commands = [{"op": "open-startup"}]
        # The new-project template already contains a camera. The sorting player
        # owns its own camera so the renderer and gameplay resolve the same view.
        self.commands.extend({"op": "delete-actor", "target": actor["Id"]} for actor in starter_actors)
        self.actors = {}
        self.bindings = {}

    def add(self, op, **args):
        self.commands.append({"op": op, **args})
        return len(self.commands) - 1

    def actor(self, label, alias, location):
        self.actors[label] = self.add("create-actor", label=label, **{"as": alias})
        self.add("set-transform", target="$" + alias, value={"location": location})
        return "$" + alias

    def component(self, owner, kind):
        alias = f"component{len(self.commands)}"
        self.add("add-component", target=owner, type=kind, **{"as": alias})
        return "$" + alias

    def property(self, component, name, value):
        self.add("set-property", target=component, name=name, value=value)

    def mesh(self, actor, location, scale, color):
        mesh = self.component(actor, "StaticMeshComponent")
        self.property(mesh, "StaticMesh", CRATE)
        self.property(mesh, "MaterialBaseColor", color)
        self.property(mesh, "RelativeTransform",
                      {"location": location, "rotation": [0, 0, 0, 1], "scale": scale})

    def box(self, owner, half_extents, kind, center=(0, 0, 0)):
        shape = self.component(owner, "BoxColliderComponent")
        self.property(shape, "Kind", kind)
        self.property(shape, "Center", center)
        self.property(shape, "HalfExtents", half_extents)

    def managed(self, owner, label, type_id, **fields):
        alias = f"binding{len(self.commands)}"
        self.bindings[label] = self.add("add-managed-component", target=owner, type=type_id, **{"as": alias})
        for field, value in fields.items():
            self.add("set-managed-field", target="$" + alias, field=field, value=value)

    def build(self):
        self.actor("Player", "player", [0, 0, 0])
        camera = self.actor("Player camera", "camera", [0, 0, 1.55])
        self.property(self.component(camera, "CameraComponent"), "FieldOfViewYDegrees", 62)

        floor = self.actor("Loading floor", "floor", [0, 0, 0])
        self.mesh(floor, [0, 0, -.10], [8, 6, .20], [.27, .30, .32, 1])
        self.box(floor, [4, 3, .10], 1, [0, 0, -.10])
        for i, (position, scale) in enumerate([
            ([3.96, 0, 1.4], [.08, 6, 2.8]), ([-3.96, 0, 1.4], [.08, 6, 2.8]),
            ([0, -2.96, 1.4], [8, .08, 2.8]), ([0, 2.96, 1.4], [8, .08, 2.8]),
        ]):
            wall = self.actor(f"Wall {i + 1}", f"wall{i}", position)
            self.mesh(wall, [0, 0, 0], scale, [.42, .44, .41, 1])
            self.box(wall, [dimension * .5 for dimension in scale], 1)

        prototype = self.actor("Parcel", "parcelPrototype", [0, 0, 0])
        self.mesh(prototype, [0, 0, 0], [.35, .31, .27], AMBER)
        self.mesh(prototype, [0, 0, .135], [.07, .315, .009], [.89, .82, .62, 1])
        self.box(prototype, [.175, .155, .135], 4)
        self.managed(prototype, "Parcel", "sorting.parcel")
        self.add("create-prefab", target=prototype, path=PARCEL)
        self.add("delete-actor", target=prototype)
        del self.actors["Parcel"], self.bindings["Parcel"]

        for label, alias, pos, color in [
            ("Destination A", "destinationA", [2.30, -.85, .90], TEAL),
            ("Destination B", "destinationB", [2.30, .95, .90], AMBER),
        ]:
            destination = self.actor(label, alias, pos)
            self.mesh(destination, [0, .59, -.12], [.81, 1.8, .21], STEEL)
            self.mesh(destination, [-.41, .59, .012], [.045, 1.8, .08], color)
            for i in range(7):
                self.mesh(destination, [0, i * .24 - .12, .012], [.76, .042, .043], GRAPHITE)

        for label, alias, pos, color, destination in [
            ("Sorter A", "sorterA", [1.45, 0, 1.40], TEAL, "$destinationA"),
            ("Sorter B", "sorterB", [0, 1.45, 1.40], AMBER, "$destinationB"),
        ]:
            station = self.actor(label, alias, pos)
            self.mesh(station, [0, 0, -.82], [.17, .17, 1.15], STEEL)
            self.mesh(station, [0, 0, -.17], [.39, .40, .22], GRAPHITE)
            self.mesh(station, [0, 0, -.035], [.34, .34, .06], color)
            self.box(station, [.30, .30, .55], 4)
            self.managed(station, label, "sorting.sorter", destination=destination, parcel=PARCEL, capacity=3)

        returns = self.actor("Return station", "returns", [-1.45, 0, 1.40])
        self.mesh(returns, [0, 0, -.49], [.42, .44, .97], STEEL)
        self.mesh(returns, [0, 0, .012], [.36, .38, .07], [.64, .12, .075, 1])
        self.box(returns, [.30, .30, .55], 4)
        self.managed(returns, "Return station", "sorting.return", sorter="$sorterA")

        sun = self.actor("Loading bay daylight", "sun", [0, 0, 2.6])
        self.add("set-transform", target=sun, value={"rotation": [0, -.7399445057805968,
                                                                   .44996625351522784, .5000124989063554]})
        sunlight = self.component(sun, "DirectionalLightComponent")
        self.property(sunlight, "Intensity", 2.8)
        self.property(sunlight, "CastShadows", True)
        sky = self.component(self.actor("Ambient", "sky", [0, 0, 0]), "SkyLightComponent")
        self.property(sky, "SkyColor", [.74, .83, .95, 1])
        self.property(sky, "Intensity", .75)
        self.add("save")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--editor", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    editor = args.editor.resolve()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    project = work / "Project/SortingRoom.antproject"
    env = os.environ.copy()
    for key, relative in {"TEMP": "tmp", "TMP": "tmp", "TMPDIR": "tmp", "DOTNET_CLI_HOME": "dotnet",
                          "NUGET_PACKAGES": "packages", "NUGET_HTTP_CACHE_PATH": "http",
                          "APPDATA": "roaming", "LOCALAPPDATA": "local"}.items():
        local = work / "scratch" / relative
        local.mkdir(parents=True, exist_ok=True)
        env[key] = str(local)
    env.update(DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_ADD_GLOBAL_TOOLS_TO_PATH="0",
               DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE="1", MSBUILDDISABLENODEREUSE="1")

    def invoke(label, command):
        result = subprocess.run(list(map(str, command)), cwd=work, env=env, capture_output=True, timeout=240)
        (work / (label + ".stdout")).write_bytes(result.stdout)
        (work / (label + ".stderr")).write_bytes(result.stderr)
        if result.returncode:
            detail = (result.stdout + result.stderr).decode("utf-8", errors="replace")
            raise RuntimeError(f"{label} failed ({result.returncode}): {detail[:1500]}\nLogs: {work}")
        return result.stdout

    invoke("create-project", [editor, "--new-project", project])
    game = project.parent / "Game"
    shutil.copytree(SAMPLE / "Game", game, ignore=shutil.ignore_patterns("bin", "obj"))
    meshes = project.parent / "Content/Meshes"
    meshes.mkdir(exist_ok=True)
    for name in ["Crate.antmesh", "Crate.antmeta"]:
        shutil.copyfile(REPO / "Samples/Phase2Gallery/Content/Meshes" / name, meshes / name)
    descriptor = json.loads(project.read_text(encoding="utf-8-sig"))
    descriptor["Modules"] = ["Game/SortingRoom.Game.csproj"]
    write(project, descriptor)
    profile = {"Version": 1, "Managed": {"Project": "Game/SortingRoom.Game.csproj",
               "Assembly": "SortingRoom.Game", "Inputs": ["Game/SortingComponents.cs"]}}
    write(project.with_suffix(".antcook"), profile)

    scene = project.parent / "Content/Scenes/Startup.antscene"
    room = Room(json.loads(scene.read_text(encoding="utf-8-sig"))["Actors"])
    room.build()
    batch = work / "build-room.json"
    write(batch, {"version": 1, "commands": room.commands})
    built = json.loads(invoke("build-room", [editor, "--project", project, "--scene-commands", batch]))
    if not built["ok"]:
        raise RuntimeError(built["error"])
    actors = {label: built["results"][index]["id"] for label, index in room.actors.items()}
    bindings = {label: built["results"][index]["id"] for label, index in room.bindings.items()}
    scene_id = built["state"]["sceneId"]
    write(game / "gameplay.json", {"version": 2, "assembly": "Game/SortingRoom.Game.dll", "saveSlot": "SortingRoom",
        "scenes": [{"id": scene_id, "player": actors["Player"], "camera": actors["Player camera"],
                    "eyeHeight": 1.55, "yaw": 0, "pitch": 0}]})
    audio = game / "Audio"
    audio.mkdir()
    sounds = REPO / "Samples/RepairStation/Game/Audio"
    shutil.copyfile(sounds / "airlock.wav", audio / "room.wav")
    shutil.copyfile(sounds / "relay.wav", audio / "sort.wav")
    write(game / "presentation.json", {
        "version": 1,
        "zones": [{"scene": scene_id, "title": "包裹分拣室",
                   "objective": "对准青色或橙色分拣台按 E 投件，转身可回收 A 台最近的包裹",
                   "ambient": "Game/Audio/room.wav", "gain": .16}],
        "cues": [{"event": event, "file": "Game/Audio/sort.wav", "notice": notice, "objective": "",
                  "gain": .40, "range": 8, "useValue": False} for event, notice in
                 [("SortAdmitted", "包裹已投递"), ("SortRejected", "分拣未完成，请检查容量和投递目标"),
                  ("ParcelReturned", "包裹已回收")]],
    })
    profile["Files"] = [{"Source": path, "Path": path} for path in (
        "Game/gameplay.json", "Game/presentation.json", "Game/Audio/room.wav", "Game/Audio/sort.wav")]
    write(project.with_suffix(".antcook"), profile)
    metadata = {"project": str(project), "scene": str(scene), "sceneId": scene_id,
                "actors": actors, "bindings": bindings, "prefab": PARCEL}
    write(work / "authoring.json", metadata)
    print(json.dumps(metadata))


if __name__ == "__main__":
    main()
