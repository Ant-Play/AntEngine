"""Build and reopen Alder Creek from its editable art and ordinary Ant project/asset/scene entry points."""

import argparse
from array import array
import json
import math
from pathlib import Path
import random
import shutil
import stat
import uuid
import wave

from PrepareArt import ASSETS, REPO, SAMPLE, digest, environment, export, publish_validated, run, write_json
import TownLayout as layout
import TownRoutes
import TownTerrain


REGIONS = (("CinemaQuarter", (0, 0, 0), 27, 38), ("DinerInterior", (14, 0, 0), 22, 32),
           ("CedarHeights", (30.6, 13, .84), 37, 44))
STREAMING_CENTERS = {"CedarHeights": (33.1, 33.5, 2)}
TERRAIN_SCENES = {"Startup": TownTerrain.FOOTHILLS, "CedarHeights": TownTerrain.CEDAR_HEIGHTS}


def tools_in(root, name):
    for item in (root / (name + ".exe"), root / "RuntimeTools" / (name + ".exe"),
                 root / "programs" / name / (name + ".exe"), root / "programs/AntEditor" / (name + ".exe")):
        if item.is_file():
            return item
    # Multi-configuration generators put each executable inside a configuration directory.
    for config in ("RelWithDebInfo", "Release", "Debug", "MinSizeRel"):
        for folder in (root, root / "RuntimeTools", root / "programs" / name, root / "programs/AntEditor"):
            item = folder / config / (name + ".exe")
            if item.is_file():
                return item
    raise FileNotFoundError(f"{name} under {root}. Build the AntEditor and AntImport targets first.")


def json_output(log):
    contents = log.read_text(encoding="utf-8-sig")
    try:
        return json.loads(contents)
    except ValueError:
        for line in reversed(contents.splitlines()):
            if line.startswith("{"):
                return json.loads(line)
        raise


def same_package(first, second):
    # Existing author files or edits in a publication must still be archived before replacement.
    def files_in(folder):
        files, directories = {}, [folder]
        while directories:
            for path in directories.pop().iterdir():
                info = path.lstat()
                if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
                    return None
                if stat.S_ISDIR(info.st_mode):
                    directories.append(path)
                elif stat.S_ISREG(info.st_mode):
                    files[path.relative_to(folder)] = info.st_size
                else:
                    return None
        return files

    manifest = "Manifest.json"
    if not (second / manifest).is_file() or digest(first / manifest) != digest(second / manifest):
        return False
    files = files_in(first)
    if files is None or files != files_in(second):
        return False
    return all(digest(first / p) == digest(second / p) for p in files)


def town_audio(folder):
    folder.mkdir(parents=True, exist_ok=True)
    hz = 22050
    for filename, duration in (("ValleyAfternoon", 12), ("CounterBell", .9)):
        target = folder / (filename + ".wav")
        if target.exists():
            continue
        rng = random.Random(173)
        samples = array("h")
        low = 0
        for i in range(int(hz * duration)):
            t = i / hz
            if filename == "CounterBell":
                signal = (math.sin(math.tau * 1180 * t) * math.exp(-8 * t) + .37 * math.sin(math.tau * 3074 * t) * math.exp(-14 * t)) * .38
            else:
                low = .971 * low + .029 * rng.uniform(-1, 1)
                signal = low * .26 + .007 * math.sin(math.tau * 81 * t) * (.5 + .5 * math.cos(math.tau * t / duration))
                for start, freq in ((.8, 2660), (1.05, 2900), (3.45, 2040), (6.72, 2380), (7.02, 2570), (9.39, 2130)):
                    dt = t - start
                    if 0 < dt < .18:
                        signal += .033 * math.sin(math.pi * dt / .18)**2 * math.sin(math.tau * (freq * dt + 780 * dt * dt))
                signal *= min(1, t / .1, (duration - t) / .1)
            samples.append(round(max(-1, min(1, signal)) * 32767))
        with wave.open(str(target), "wb") as output:
            output.setparams((1, 2, hz, 0, "NONE", "not compressed"))
            output.writeframes(samples.tobytes())


class TownBuild:
    def __init__(self, tools, work, art, in_place=False):
        self.tools, self.work, self.art = tools, work, art
        self.in_place = in_place
        self.root = SAMPLE if in_place else work / "Project"
        self.project = self.root / "AlderCreek.antproject"
        self.env = environment(work)
        self.logs = work / "logs"
        self.assets = {}

    def invoke(self, label, command, read=False):
        out = self.logs / (label + ".log")
        run(command, out, self.work, self.env)
        return json_output(out) if read else None

    def open_project(self):
        authored = SAMPLE / "AlderCreek.antproject"
        if authored.is_file():
            # A copied checkout is an independent author's project. Its scenes, scripts and
            # rendering settings become authoritative on first open.
            if not self.project.is_file():
                self.root.mkdir(parents=True, exist_ok=True)
                for source in (authored, authored.with_suffix(".antcook")):
                    shutil.copyfile(source, self.root / source.name)
                for part in ("Content", "Config", "Game", "Shaders"):
                    shutil.copytree(SAMPLE / part, self.root / part, dirs_exist_ok=True,
                                    ignore=shutil.ignore_patterns("Imported", "bin", "obj", "__pycache__"))
            descriptor = json.loads(self.project.read_text(encoding="utf-8-sig"))
            if descriptor["Name"] != "Alder Creek":
                raise RuntimeError(f"Unrelated project at {self.project}")
            self.profile = json.loads(self.project.with_suffix(".antcook").read_text(encoding="utf-8-sig"))
            write_json(self.work / "location.json", {"project": str(self.project), "editable": True})
            return
        if not self.project.exists():
            self.root.mkdir(parents=True, exist_ok=True)
            self.invoke("new-project", [tools_in(self.tools, "AntEditor"), "--new-project", self.project])
        descriptor = json.loads(self.project.read_text(encoding="utf-8-sig"))
        if descriptor["Name"] not in ("AlderCreek", "Alder Creek"):
            raise RuntimeError(f"Existing work directory belongs to {descriptor['Name']}")
        descriptor["Name"] = "Alder Creek"
        descriptor["Modules"] = ["Game/AlderCreek.Game.csproj"]
        write_json(self.project, descriptor)
        game = self.root / "Game"
        shutil.copytree(SAMPLE / "Game", game, dirs_exist_ok=True, ignore=shutil.ignore_patterns("bin", "obj"))
        shutil.copytree(SAMPLE / "Config", self.root / "Config", dirs_exist_ok=True)
        shutil.copytree(SAMPLE / "Shaders", self.root / "Shaders", dirs_exist_ok=True)
        town_audio(game / "Audio")
        profile_path = self.project.with_suffix(".antcook")
        self.profile = json.loads(profile_path.read_text(encoding="utf-8-sig")) if profile_path.exists() else {"Version": 1}
        self.profile["Managed"] = {"Project": "Game/AlderCreek.Game.csproj", "Assembly": "AlderCreek.Game",
                                 "Inputs": ["Game/TownLife.cs", "Game/Coffee.cs", "Game/Activities.cs"]}
        write_json(profile_path, self.profile)

    def import_assets(self):
        importer = tools_in(self.tools, "AntImport")
        tool_hash = digest(importer)
        for name in ASSETS:
            source = self.art / "glb" / (name + ".glb")
            target = self.root / "Content" / "Imported" / name
            marker = self.work / "imports" / (name + ".json")
            seed = SAMPLE / "SourceArt/IdentitySeeds" / (name + ".json")
            key = {"glb": digest(source), "importer": tool_hash, "target": str(target),
                 "identitySeed": digest(seed) if seed.is_file() else None}
            previous = json.loads(marker.read_text(encoding="utf-8")) if marker.is_file() else {}
            manifest = target / "import.antimport.json"
            if previous.get("Key") != key or not manifest.exists():
                command = [importer, "--source", source, "--destination", target, "--asset-prefix", "asset://Game/Imported/" + name]
                if seed.is_file():
                    command.extend(("--identity-seed", seed))
                result = self.invoke("import-" + name, command, True)
                if not result["Published"]:
                    raise RuntimeError(result)
                write_json(marker, {"Key": key, "Assets": result["Assets"]})
                previous = {"Assets": result["Assets"]}
            self.assets[name] = previous["Assets"]
            print(f"{name}: {len(self.assets[name])} native assets", flush=True)
        fields, terrain_report = TownTerrain.materialize(self.root / "Content", self.art)
        self.perimeter = list(TownTerrain.boundary_boxes(fields[TownTerrain.FOOTHILLS]))
        terrain_report["PublicRealm"]["perimeterBoxes"] = len(self.perimeter)
        regions_path = self.root / "Config/regions.json"
        if regions_path.is_file():
            config = json.loads(regions_path.read_bytes())
            region = next(item for item in config["Regions"] if item["Scene"].endswith("/CedarHeights.antscene"))
            if (region["Origin"] == [13, 30.6, .84] and region.get("StreamingCenter") == [29, 35, 3] and
                    (region["LoadRadius"], region["UnloadRadius"]) == (25, 32)):
                _, _, load_radius, unload_radius = next(entry for entry in REGIONS if entry[0] == "CedarHeights")
                region.update(StreamingCenter=layout.ant(STREAMING_CENTERS["CedarHeights"]),
                              LoadRadius=load_radius, UnloadRadius=unload_radius)
                write_json(regions_path, config)
            terrain_report["Hillside"]["regionCoverage"] = TownTerrain.cedar_coverage(fields, region)
        write_json(self.work / "terrain.json", terrain_report)

    def prepare_terrain_scene(self, path, state):
        source = TERRAIN_SCENES.get(path.stem)
        if source is None:
            return state
        visual = next(a["AssetPath"] for a in self.assets[source.group] if a["Key"] == "mesh:" + source.node)

        def props(component):
            return {p["Name"]: p["Value"] for p in component["Properties"]}

        [(owner, mesh)] = [(a, c) for a in state["Actors"] for c in a["Components"]
                           if c["Type"] == "StaticMeshComponent" and props(c).get("StaticMesh") == visual]
        commands = layout.Scene()
        commands.add("open", path=f"asset://Game/Scenes/{path.name}")
        if not any(c["Type"] == "HeightfieldColliderComponent" and props(c).get("Heightfield") == source.asset_path
                   for c in owner["Components"]):
            layout_component = commands.component(owner["Id"], "HeightfieldColliderComponent")
            commands.props(layout_component, Heightfield=source.asset_path)
            commands.add("reparent-component", target=layout_component, parent=mesh["Id"])
        if source == TownTerrain.FOOTHILLS:
            boundary = next((a for a in state["Actors"] if a["Label"] == layout.PERIMETER_LABEL), None)
            if boundary is None:
                layout.terrain_perimeter(commands, commands.actor(layout.PERIMETER_LABEL), self.perimeter)
            else:
                components = [c for c in boundary["Components"] if c["Type"] == "BoxColliderComponent"]
                current = [(props(c)["Center"], props(c)["HalfExtents"]) for c in components]
                same = len(current) == len(self.perimeter) and all(
                    math.dist(a, b) < 1e-8 for pair, other in zip(current, self.perimeter) for a, b in zip(pair, other))
                if not same:
                    for c in components:
                        commands.add("remove-component", target=c["Id"])
                    layout.terrain_perimeter(commands, boundary["Id"], self.perimeter)
        if len(commands.commands) == 1:
            return state
        commands.add("save")
        batch = self.work / "commands" / (path.stem + "-terrain.json")
        write_json(batch, {"version": 1, "commands": commands.commands})
        result = self.invoke("terrain-" + path.stem, [tools_in(self.tools, "AntEditor"), "--project", self.project,
                             "--scene-commands", batch], True)
        if not result["ok"]:
            raise RuntimeError(result["error"])
        return json.loads(path.read_text(encoding="utf-8-sig"))

    def make_scenes(self):
        scene_dir = self.root / "Content" / "Scenes"
        if (SAMPLE / "AlderCreek.antproject").is_file():
            for path in sorted(scene_dir.glob("*.antscene")):
                scene = json.loads(path.read_text(encoding="utf-8-sig"))
                scene = self.prepare_terrain_scene(path, scene)
                write_json(self.work / "authoring" / (path.stem + ".json"), {"SceneId": scene["SceneId"],
                           "Actors": {actor["Label"]: actor["Id"] for actor in scene["Actors"]}})
            print(f"Editor project: {self.project}", flush=True)
            return
        roads = json.loads((SAMPLE / "SourceArt/Districts/PublicRealm.route.json").read_text())
        hills = json.loads((SAMPLE / "SourceArt/Districts/Hillside.route.json").read_text())
        frontage = json.loads((SAMPLE / "SourceArt/Districts/StreetNeighbours.route.json").read_text())
        for name in ("Startup", *(r[0] for r in REGIONS)):
            scene = layout.Scene()
            target = scene_dir / (name + ".antscene")
            if target.is_file():
                original = json.loads(target.read_text(encoding="utf-8-sig"))
                ids = {a["Label"]: a["Id"] for a in original["Actors"]}
                if name != "Startup" or "Town player" in ids:
                    write_json(self.work / "authoring" / (name + ".json"), {"SceneId": original["SceneId"], "Actors": ids})
                    continue
            if name == "Startup":
                scene.add("open-startup")
                for old in original["Actors"]:
                    scene.add("delete-actor", target=old["Id"])
                layout.shell(scene, self.assets, roads, frontage, self.perimeter)
                scene.add("save")
            else:
                scene.add("new")
                if name == "CinemaQuarter":
                    layout.plaza(scene, self.assets)
                elif name == "DinerInterior":
                    layout.diner(scene, self.assets)
                else:
                    layout.heights(scene, self.assets, hills)
                scene.add("save-as", path=f"asset://Game/Scenes/{name}.antscene")
            batch = self.work / "commands" / (name + ".json")
            write_json(batch, {"version": 1, "commands": scene.commands})
            result = self.invoke("author-" + name, [tools_in(self.tools, "AntEditor"), "--project", self.project,
                               "--scene-commands", batch], True)
            if not result["ok"]:
                raise RuntimeError(result["error"])
            write_json(self.work / "authoring" / (name + ".json"), {"SceneId": result["state"]["sceneId"],
                "Actors": {label: result["results"][idx]["id"] for label, idx in scene.aliases.items()}})
        shell = json.loads((self.work / "authoring/Startup.json").read_text())
        game = self.root / "Game"
        write_json(game / "gameplay.json", {"version": 2, "assembly": "Game/AlderCreek.Game.dll", "saveSlot": "AlderCreek",
                   "scenes": [{"id": shell["SceneId"], "player": shell["Actors"]["Town player"],
                              "camera": shell["Actors"]["Town camera"], "eyeHeight": 1.60, "walkSpeed": 2.65,
                              "stepHeight": .29, "radius": .25, "height": 1.77, "yaw": 42, "pitch": 2, "interactionDistance": 2.6}]})
        write_json(game / "presentation.json", {"version": 1, "zones": [{"scene": shell["SceneId"], "title": "Alder Creek · 桤木溪",
                   "objective": "{forward} 前进 · {interact} 与镇民交谈 · F6 切换下午与蓝调时刻", "ambient": "Game/Audio/ValleyAfternoon.wav", "gain": .40}],
                   "cues": [{"event": "TownGreeting", "file": "Game/Audio/CounterBell.wav", "notice": "街坊",
                            "objective": "", "gain": .13, "range": 4.0, "useValue": True}]})
        write_json(self.root / "Config" / "regions.json", {"Version": 1, "Regions": [{"Scene": f"asset://Game/Scenes/{n}.antscene",
                   "Origin": layout.ant(origin), "LoadRadius": near, "UnloadRadius": far,
                   **({"StreamingCenter": layout.ant(STREAMING_CENTERS[n])} if n in STREAMING_CENTERS else {})}
                   for n, origin, near, far in REGIONS]})
        self.profile["DeferredScenes"] = [f"asset://Game/Scenes/{r[0]}.antscene" for r in REGIONS]
        self.profile["Files"] = [{"Source": src, "Path": dst} for src, dst in (
            ("Config/regions.json", "Game/regions.json"), ("Config/Rendering.json", "Game/rendering.json"),
            *((p, p) for p in ("Game/gameplay.json", "Game/presentation.json", "Game/ArtCredits.txt", "Game/Play.cmd",
                                "Game/Play-1440p.cmd", "Game/Play-2160p.cmd", "Game/Audio/ValleyAfternoon.wav",
                              "Game/Audio/CounterBell.wav")))]
        actors = {r[0]: json.loads((self.work / "authoring" / (r[0] + ".json")).read_text())["Actors"] for r in REGIONS}
        source_scenes = {n: json.loads((scene_dir / (n + ".antscene")).read_text(encoding="utf-8-sig")) for n in actors}
        walking = TownRoutes.walkthrough(actors)
        for file, data in (("MainWalk", walking), ("MainCamera", TownRoutes.camera_tour(walking)),
                         ("Subjects", TownRoutes.portrait_subjects(actors, source_scenes))):
            path = "Game/Tours/" + file + ".json"
            write_json(self.root / path, data)
            self.profile["Files"].append({"Source": path, "Path": path})
        write_json(self.project.with_suffix(".antcook"), self.profile)
        print(f"Editor project: {self.project}", flush=True)

    def stage(self, full, dotnet_root=None, *, cache=None):
        name = "PortableStage" if dotnet_root else ("ReferenceStage" if full else "Stage")
        stage = self.work / name
        revision = uuid.uuid4().hex
        pending = self.work / "Publishing" / revision
        pending.mkdir(parents=True)
        candidate = pending / stage.name
        report_name = stage.name + ".cook.json"
        command = [tools_in(self.tools, "AntCook"), "--project=" + str(self.project), "--stage=" + str(candidate),
                 "--cache=" + str(cache if cache is not None else self.work / "CookCache"), "--report=" + str(pending / report_name)]
        if full:
            command.append("--full-resident")
        if dotnet_root:
            command.append("--dotnet-root=" + str(dotnet_root))
        label = {"PortableStage": "portable", "ReferenceStage": "reference", "Stage": "virtual"}[name]
        self.invoke("cook-" + label, command)
        self.invoke("validate-" + label, [candidate / "AntRuntime.exe", "--validate-only", "--rhi=null"])
        archive = self.work / "Revisions" / revision
        for target in (candidate, stage, archive):
            if not target.resolve().is_relative_to(self.work.resolve()) or target.is_symlink():
                raise ValueError(f"Unexpected stage publication path {target}")
        identical = False
        if stage.exists():
            if not (stage / "Manifest.json").is_file() or not (stage / "Runtime.antproject").is_file():
                raise RuntimeError(f"Cannot archive an unrecognized output directory {stage}")
            identical = same_package(candidate, stage)
        if identical:
            # Only the just-cooked duplicate in this publication's private directory is disposable.
            expected = self.work.resolve() / "Publishing" / revision / name
            if candidate.resolve() != expected:
                raise RuntimeError(f"Unexpected candidate location {candidate}")
            shutil.rmtree(candidate)
        else:
            if stage.exists():
                archive.mkdir(parents=True)
                stage.rename(archive / stage.name)
            try:
                candidate.rename(stage)
            except OSError:
                if (archive / stage.name).is_dir() and not stage.exists():
                    (archive / stage.name).rename(stage)
                raise
        report = self.work / report_name
        if report.exists() and not identical:
            archive.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(report, archive / report_name)
        receipt = json.loads((pending / report_name).read_text(encoding="utf-8-sig"))
        receipt["PublishedDirectory"] = str(stage)
        receipt["ReusedIdenticalPublication"] = identical
        write_json(report, receipt)
        print(f"Validated {stage}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--blender", type=Path, help="Blender executable, only needed to re-export edited art")
    parser.add_argument("--tools", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--art", type=Path, help="Shared, fingerprinted GLB cache")
    parser.add_argument("--full-reference", action="store_true")
    parser.add_argument("--dotnet-root", type=Path, help="Also publish PortableStage with the project's own .NET runtime from this installation")
    parser.add_argument("--in-place", action="store_true", help="Materialize and cook the editable project under Samples/AlderCreek")
    parser.add_argument("--reexport", action="store_true", help="Re-evaluate the editable Blender sources even for a published art revision")
    parser.add_argument("--publish-art", action="store_true", help="Publish verified portable GLBs and their native identities after import")
    parser.add_argument("--through", choices=("import", "author", "stage"), default="stage",
                        help="Last production step to run; completed earlier steps reuse their normal outputs")
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    art = args.art.resolve() if args.art else work / "Art"
    import msvcrt
    with (work / "town-build.lock").open("a+b") as lock:
        if not lock.tell():
            lock.write(b"\0")
            lock.flush()
        lock.seek(0)
        msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        export(args.blender.resolve() if args.blender else None, art, ASSETS, force=args.reexport)
        build = TownBuild(args.tools.resolve(), work, art, args.in_place)
        build.open_project()
        build.import_assets()
        if args.publish_art:
            publish_validated(art, build.project)
        if args.through == "import":
            return
        build.make_scenes()
        if args.through == "author":
            return
        build.stage(False)
        if args.full_reference:
            build.stage(True)
        if args.dotnet_root:
            build.stage(False, args.dotnet_root.resolve())


if __name__ == "__main__":
    main()
