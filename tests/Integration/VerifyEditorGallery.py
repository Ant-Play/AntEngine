"""Author a fresh unconfigured Blank level, package it and compare real editor/player views."""
import json
import os
from pathlib import Path
import re
import struct
import sys

from VerifyGameTemplates import invoke, simulate, staged_workspace


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def frame(root, *args):
    log = invoke(root, *args, "--render-hidden", "--rhi=d3d12", "--rhi-validation=required", "--frame-report")
    check("[Error]" not in log and "D3D12 ERROR" not in log, "rendering reported an error")
    prefix = "AntRenderFrameReport "
    return next(json.loads(row.split(prefix, 1)[1]) for row in log.splitlines() if prefix in row)


def pixels(path, width, height):
    content = path.read_bytes()
    match = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\r?\n", content)
    check(match and tuple(map(int, match.groups())) == (width, height), "capture dimensions do not match")
    check(len(content) - match.end() == 3 * width * height, "capture payload is incomplete")
    return memoryview(content)[match.end():]


def verify(directory, author, editor, cook):
    root = directory / "Helios"
    os.environ["ANT_EDITOR_GALLERY_OUT"] = str(root)
    invoke(directory, author, "[Gallery]")
    del os.environ["ANT_EDITOR_GALLERY_OUT"]
    project = root / "Helios.antproject"
    scene = root / "Content/Scenes/Atrium.antscene"
    config = root / "Config/Rendering.json"
    original = [p.read_bytes() for p in (project, scene, config)]
    startup = "asset://Game/Scenes/Atrium.antscene"
    check(json.loads(original[0])["StartupScene"] == startup, "the wrong project level was promoted")
    check(json.loads(original[2])["DefaultPreset"] == "Gallery", "missing authored lighting")
    viewport = frame(directory, editor, "--project", project, "--window-size=1600x900", "--layout=level",
                     "--max-frames", "96", f"--viewport-capture={directory / 'editor.ppm'}")
    width, height = (viewport["view"][k] for k in ("width", "height"))
    stage = directory / "Stage"
    receipt = directory / "cook.json"
    invoke(directory, cook, f"--project={project}", f"--stage={stage}",
           f"--report={receipt}", f"--cache={directory / 'Cache'}")
    check(json.loads(receipt.read_bytes())["StartupScene"] == startup, "cook selected a different level")
    player = frame(directory, stage / "AntRuntime.exe", "--frames=96", "--render-hz=60",
                   f"--resolution={width}x{height}", f"--frame-capture={directory / 'runtime.ppm'}")
    for view in (viewport, player):
        lighting = view["lighting"]
        check(view["frame"] == 96 and view["visible"] > 150 and view["lights"] == 5, "incomplete gallery")
        check(lighting["localShadowLights"] == 3 and lighting["giProbeCount"] > 0 and
              lighting["vsmResidentPages"] > 0 and lighting["photographicCamera"] and
              lighting["screenReflections"] and lighting["temporalHistory"], "rendering feature mismatch")
        check(view["skySource"] == "environment" and not view["editorSelectionDraws"], "unexpected overlay or sky")
    check(viewport["primitives"] == player["primitives"] and viewport["visible"] == player["visible"],
          "the editor and runtime disagree about the geometry")
    a = pixels(directory / "editor.ppm", width, height)
    b = pixels(directory / "runtime.ppm", width, height)
    difference = sum(abs(x - y) for x, y in zip(a, b)) / len(a)
    # TAA, GI updates and automatic exposure can differ slightly at the frame boundary.
    check(difference < 3 and max(a) - min(a) > 120, f"inconsistent or empty level capture (MAE {difference})")
    # A bounded validation must not send runtime frame arguments when a stage is not being played.
    validated = invoke(directory, editor, "--project", project, f"--stage={directory / 'Checked'}",
                       "--rhi=null", "--max-frames=3", "--render-hidden")
    result = json.loads(validated.split("AntRuntimeResult ")[-1])
    check(result["validatedOnly"] and result["success"], "validation unexpectedly played the staged level")
    check(original == [p.read_bytes() for p in (project, scene, config)], "render or cook changed the project")
    print(json.dumps(dict(width=width, height=height, meanAbsoluteDifference=difference,
                          visible=viewport["visible"], lighting=viewport["lighting"])))
    scene_id = json.loads(original[1])["SceneId"]
    controls = root / f"Config/Sequences/{scene_id}.json"
    check(controls.read_bytes() == (stage / f"Game/Sequences/{scene_id}.json").read_bytes(),
          "the sequence did not survive Cook")
    check(viewport["sequence"]["frame"] == player["sequence"]["frame"] == -1,
          "opening a level should not automatically drive its sequence")
    preview = frame(directory, editor, "--project", project, "--window-size=1600x900", "--sequence-frame=90",
                    "--max-frames=64", f"--viewport-capture={directory / 'sample.ppm'}")
    x, y = (preview["view"][k] for k in ("width", "height"))
    rendered = frame(directory, stage / "AntRuntime.exe", "--frames=64", "--render-hz=60",
                     f"--resolution={x}x{y}", "--sequence-frame=90", f"--frame-capture={directory / 'movie.ppm'}")
    for capture in (preview, rendered):
        check(capture["sequence"] == dict(actors=3, camera=True, frame=90, missing=0), "invalid shot bindings")
    a = pixels(directory / "sample.ppm", x, y)
    b = pixels(directory / "movie.ppm", x, y)
    delta = sum(abs(v - w) for v, w in zip(a, b)) / len(a)
    check(delta < 3 and preview["visible"] == rendered["visible"], f"sequence preview mismatch {delta}")
    live = frame(directory, stage / "AntRuntime.exe", "--frames=91", "--render-hz=30",
                 f"--resolution={x}x{y}", "--play-sequence", f"--frame-capture={directory / 'play.ppm'}")
    check(abs(live["sequence"]["frame"] - 90) < .001 and live["sequence"]["actors"] == 3,
          "sequence clock did not advance at the authored frame rate")
    moving = pixels(directory / "play.ppm", x, y)
    check(sum(abs(v-w) for v, w in zip(a, moving)) / len(a) < 8, "playback and scrub did not converge")
    print(json.dumps(dict(sequence=rendered["sequence"], meanAbsoluteDifference=delta, runtimeFrame=live["sequence"]["frame"])))
    verify_export(directory, editor, project)
    check(original == [p.read_bytes() for p in (project, scene, config)], "sequence editing leaked into the level")


def verify_export(directory, editor, project):
    output = project.parent / "Saved/Sequences"
    before = set(output.glob("Take-*"))
    run = invoke(directory, editor, "--project", project, "--render-hidden", "--rhi=d3d12",
                 "--window-size=960x540", "--max-frames=21", "--export-sequence=31:39",
                 "--rhi-validation=required")
    check("Sequence exported " in run, "sequence export missing")
    created = set(output.glob("Take-*")) - before
    check(len(created) == 1, "expected exactly one sequence export")
    folder = created.pop()
    data = json.loads((folder / "manifest.json").read_bytes())
    check(data["FirstFrame"] == 31 and data["LastFrame"] == 39 and data["FramesPerSecond"] == 30 and
          data["Format"] == "PNG", "wrong export manifest")
    images = sorted(folder.glob("frame-*.png"))
    check([p.name for p in images] == [f"frame-{i:06d}.png" for i in range(31, 40)], "missing sequence frames")
    check(images[0].read_bytes() != images[-1].read_bytes(), "the exported shot never moved")
    check(all(p.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n" for p in images), "expected PNG files")
    invoke(directory, editor, "--project", project, "--render-hidden", "--rhi=d3d12",
           "--max-frames=14", "--export-sequence=179:181", fail=True)
    check(set(output.glob("Take-*")) == before | {folder}, "invalid range created a take")
    # A narrow, odd-sized portrait render must neither stretch the dock nor inherit its size.
    portrait = frame(directory, editor, "--project", project, "--window-size=960x540", "--max-frames=15",
                     "--sequence-size=541x961", "--export-sequence=32:34")
    check((portrait["view"]["width"], portrait["view"]["height"]) == (541, 961),
          "the sequence was not rendered at the requested resolution")
    take, = set(output.glob("Take-*")) - before - {folder}
    info = json.loads((take / "manifest.json").read_bytes())
    check((info["Width"], info["Height"]) == (541, 961), "portrait metadata mismatch")
    for number in range(32, 35):
        header = (take / f"frame-{number:06d}.png").read_bytes()[:24]
        check(struct.unpack(">II", header[16:]) == (541, 961), "incorrect PNG resolution")


def verify_movie(directory, author, editor, decoder):
    root = directory / "Passage"
    os.environ["ANT_EDITOR_SEQUENCE_OUT"] = str(root)
    invoke(directory, author, "[SequenceProject]")
    del os.environ["ANT_EDITOR_SEQUENCE_OUT"]
    project = root / "Passage.antproject"
    scene = root / "Content/Scenes/Startup.antscene"
    original = scene.read_bytes()
    invoke(directory, editor, "--project", project, "--render-hidden", "--rhi=d3d12",
           "--max-frames=44", "--sequence-format=mp4", "--window-size=960x540", "--sequence-size=1280x720",
           "--export-sequence=32:63", "--rhi-validation=required")
    movie, = root.glob("Saved/Sequences/Take-*/Sequence.mp4")
    info = json.loads(invoke(directory, decoder, movie))
    data = json.loads((movie.parent / "manifest.json").read_bytes())
    check(data["Format"] == "H264" and data["Width"] == info["width"] and data["Height"] == info["height"],
          "the decoded frame buffer has a different size from the export")
    check((info["width"], info["height"]) == (1280, 720), "movie resolution inherited the window size")
    check(info["frames"] == 32 and info["fps"] == 30 and info["motion"] > 3 and info["maximumY"] > 130,
          "encoded sequence missing frames or camera motion")
    check(info["first100ns"] == 0 and abs(info["last100ns"] - 31e7/30) < 1000, "bad presentation timestamps")
    check(scene.read_bytes() == original, "export changed the authored level")
    print(json.dumps(info))


def verify_views(directory, author, editor, _cook):
    root = directory / "Helios"
    os.environ["ANT_EDITOR_GALLERY_OUT"] = str(root)
    try:
        invoke(directory, author, "[Gallery]")
    finally:
        del os.environ["ANT_EDITOR_GALLERY_OUT"]
    project = root / "Helios.antproject"
    scene = root / "Content/Scenes/Atrium.antscene"
    files = [project, scene, root / "Config/Rendering.json"]
    before = [file.read_bytes() for file in files]
    views, images = [], []
    width, height = 1600, 900
    for option in ("--quad-view", "--section-view"):
        screenshot = directory / f"{option}.ppm"
        report = frame(directory, editor, "--project", project, f"--window-size={width}x{height}",
                       "--max-frames", "58", "--select-actor=Portal trim West0", option, f"--window-capture={screenshot}")
        view = report["view"]
        check(350 <= view["width"] < width * .52 and 230 <= view["height"] < height * .56,
              "primary pane did not share the viewport")
        check(report["lighting"]["vsmResidentPages"] > 0 and report["visible"] > 100,
              "four views lost the lit camera")
        views.append(view)
        images.append(pixels(screenshot, width, height))

    def sample(region):
        x0, y0, x1, y1 = region
        offsets = [3*(y*width+x) for y in range(y0, y1, 2) for x in range(x0, x1, 2)]
        a, b = ([int(image[k]) for k in offsets] for image in images)
        check(max(a) - min(a) > 60 and max(b) - min(b) > 60, "orthographic pane lacks contrast")
        return sum(abs(x - y) for x, y in zip(a, b)) / len(a)

    # Exclude headers, splitters and the measurement overlays. A check on the
    # client area catches a missing texture upload even if panel titles render.
    changes = [sample(region) for region in ((45, 145, 525, 435), (45, 560, 520, 813), (655, 560, 1140, 813))]
    check(min(changes) > 2, f"section depth did not affect the geometry {changes}")
    check(views[0] == views[1], "clipping a work plane changed the perspective viewport")
    check(before == [file.read_bytes() for file in files], "section preview modified the authored files")
    print(json.dumps(dict(view=views[0], planeChanges=changes)))


def verify_graph(directory, author, editor, cook):
    root = directory / "Cobalt"
    os.environ["ANT_EDITOR_GALLERY_OUT"] = str(root)
    try:
        invoke(directory, author, "[Glaze]")
    finally:
        del os.environ["ANT_EDITOR_GALLERY_OUT"]
    project = root / "Cobalt.antproject"
    surface = root / "Content/Starter/Bronze.antmat"
    before = surface.read_bytes()
    graph = json.loads(next(line.split("=", 1)[1] for line in before.decode().splitlines()
                            if line.startswith("EditorGraph = ")))
    check(len(graph["Nodes"]) == 11 and graph["Version"] == 1, "material graph did not persist")
    ref = "asset://Game/Starter/Bronze.antmat"
    captures = []
    for width, height in ((960, 540), (1600, 900)):
        capture = directory / f"graph-{width}.ppm"
        report = frame(directory, editor, "--project", project, f"--window-size={width}x{height}",
                       f"--inspect-asset={ref}", "--material-graph", "--max-frames", "42",
                       f"--window-capture={capture}")
        pixels(capture, width, height)
        view = report["view"]
        check(isinstance(view["width"], int) and 200 <= view["width"] < width // 2 and
              view["height"] >= 160 and report["primitives"] >= 1, "missing live material preview")
        captures.append(view)
    receipt = directory / "cook.json"
    stage = directory / "Stage"
    invoke(directory, cook, f"--project={project}", f"--stage={stage}",
           f"--report={receipt}", f"--cache={directory / 'Cache'}")
    rows = json.loads(receipt.read_bytes())["Assets"]
    cooked = next(x for x in rows if x["LogicalPath"] == ref)
    text = (stage / cooked["StagedPath"]).read_text()
    check("EditorGraph" not in text and "AntMaterial 16" not in text,
          "cooked data retained editable nodes")
    check(len(cooked["DependencyAssetIds"]) == 3 and "AlloyMasks.anttex" in text, "texture binding lost")
    prop = lambda key: next(line.split("=", 1)[1] for line in text.splitlines() if line.startswith(key + " ="))
    check(abs(float(prop("Roughness")) - .46) < 1e-5 and abs(float(prop("ClearcoatFactor")) - .71) < 1e-5,
          "cooked constants have diverged")
    game = frame(directory, stage / "AntRuntime.exe", "--frames=60", "--render-hz=60",
                 "--resolution=1280x720", f"--frame-capture={directory / 'run.ppm'}")
    rendered = pixels(directory / "run.ppm", 1280, 720)
    check(game["frame"] == 60 and game["visible"] > 8 and max(rendered) - min(rendered) > 110,
          "staged material project failed to render")
    check(surface.read_bytes() == before, "inspection or cook modified the material source")
    print(json.dumps(dict(nodes=len(graph["Nodes"]), captures=captures,
                          dependencies=len(cooked["DependencyAssetIds"]), objects=game["visible"])))


def verify_variant(directory, author, editor, cook):
    root = directory / "Switchback"
    os.environ["ANT_EDITOR_GALLERY_OUT"] = str(root)
    invoke(directory, author, "[PlayerVariant]")
    del os.environ["ANT_EDITOR_GALLERY_OUT"]
    project = root / "Switchback.antproject"
    scene = root / "Content/Scenes/HighPass.antscene"
    gameplay = root / "Game/gameplay.json"
    hud = root / "Game/presentation.json"
    original = [path.read_bytes() for path in (project, scene, gameplay, hud)]
    controls = json.loads(original[2])
    level = json.loads(original[1])
    zones = json.loads(original[3])["zones"]
    check(len(zones) == 2 and any(z["scene"] == level["SceneId"] and z["title"] == "HighPass" for z in zones),
          "the new level has no matching presentation")
    check(len(controls["scenes"]) == 2, "original controls were overwritten")
    binding = next(item for item in controls["scenes"] if item["id"] == level["SceneId"])
    actors = {a["Label"]: a["Id"] for a in level["Actors"]}
    check(binding["player"] == actors["Player"] and binding["camera"] == actors["Camera"], "stale IDs")
    check(binding["walkSpeed"] == 4.2 and binding["cameraDistance"] == 4.25, "settings were lost")
    play = json.loads(invoke(directory, editor, "--project", project, "--smoke-play-viewport"))
    check(play["ok"] and play["managedComponents"] == 2 and play["documentUnchanged"] and
          play["repeatedCacheHit"], "saved variant did not activate in the editor")
    check(play["runningSteps"] == play["pausedSteps"] < play["singleStep"] < play["resumedSteps"],
          "play, pause or single step failed")
    receipt = directory / "cook.json"
    invoke(directory, cook, f"--project={project}", f"--stage={directory / 'Stage'}",
           f"--report={receipt}", f"--cache={directory / 'Cache'}")
    check(json.loads(receipt.read_bytes())["StartupScene"] == "asset://Game/Scenes/HighPass.antscene",
          "cook did not use the new startup level")
    game = simulate(directory, "run", 60, [(1, 87), (50, -87)])
    check(game["position"][0] > 1.5, "the configured player did not move")
    check(original == [p.read_bytes() for p in (project, scene, gameplay, hud)], "play changed authoring data")
    print(json.dumps(dict(level=level["SceneId"], play=play, position=game["position"])))


if __name__ == "__main__":
    tests, editor_exe, cooker, scratch = map(Path, sys.argv[1:5])
    if "--movie" in sys.argv[5:]:
        import ctypes
        try:
            for library in ("mfplat", "mfreadwrite"):
                ctypes.WinDLL(library, winmode=0x800)
        except OSError:
            print("Windows Media Foundation is unavailable")
            sys.exit(79)
        run = verify_movie
    elif "--views" in sys.argv[5:]:
        run = verify_views
    elif "--graph" in sys.argv[5:]:
        run = verify_graph
    else:
        run = verify_variant if "--player" in sys.argv[5:] else verify
    with staged_workspace(scratch, "gallery-") as output:
        run(Path(output), tests.resolve(), editor_exe.resolve(), cooker.resolve())
