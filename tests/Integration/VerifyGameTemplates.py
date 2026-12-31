"""Exercise generated projects using the same tools shipped beside AntEditor."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
from contextlib import contextmanager


@contextmanager
def staged_workspace(scratch, prefix):
    """Allow Windows to release the last process image in a freshly staged test package."""
    directory = tempfile.TemporaryDirectory(prefix=prefix, dir=scratch.resolve())
    try:
        yield Path(directory.name)
    finally:
        # Retry only staging teardown. A failed tool or gameplay check must always fail the run.
        for attempt in range(8):
            try:
                directory.cleanup()
                break
            except PermissionError as error:
                if getattr(error, "winerror", None) not in (5, 32, 33) or attempt == 7:
                    raise
                time.sleep(min(.05 * 2 ** attempt, .8))


def read(path):
    return json.loads(path.read_bytes())


def invoke(cwd, *args, fail=False):
    env = dict(os.environ, DOTNET_ADD_GLOBAL_TOOLS_TO_PATH="0",
               DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE="1")
    result = subprocess.run(args, cwd=cwd, env=env, timeout=105, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW)
    text = result.stdout.decode("utf-8", errors="replace")
    if (result.returncode == 0) == fail:
        detail = text[-2400:]
        for row in text.splitlines():
            if row.startswith("AntRuntimeResult "):
                try:
                    detail = str(json.loads(row.split(" ", 1)[1]).get("error", "")) + "\n" + detail
                except ValueError:
                    pass
        raise RuntimeError(f"Unexpected exit {result.returncode} for {args}\n{detail}")
    return text


def simulate(root, label, frames, keys=(), hz=60, replay=None):
    run = root / label
    run.mkdir()
    args = [root / "Stage/AntRuntime.exe", "--render-hidden", "--rhi=null",
            f"--frames={frames}", f"--render-hz={hz}", f"--save={run / 'state.json'}",
            f"--log={run / 'game.log'}"]
    if replay:
        args.append(f"--replay={replay}")
    else:
        route = [dict(frame=n, type="down" if key > 0 else "up", key=abs(key)) for n, key in keys]
        (run / "keys.json").write_text(json.dumps(route), encoding="utf-8")
        args.extend([f"--device-route={run / 'keys.json'}", f"--record={run / 'actions.json'}"])
    result = json.loads(invoke(run, *args).split("AntRuntimeResult ")[-1])
    assert result["success"] and result["gameplay"]["fixedSteps"] == frames * 60 // hz
    return result["gameplay"]


def render_report(work, *args):
    output = invoke(work, *args, "--render-hidden", "--rhi=d3d12", "--rhi-validation=required", "--frame-report")
    report = next(line.split("AntRenderFrameReport ", 1)[1] for line in output.splitlines()
                  if "AntRenderFrameReport " in line)
    return json.loads(report)


def check_rendering(root, editor, cook):
    # Check actual passes and resident pages. Enabling a flag alone cannot satisfy this test.
    for key in ("blank", "first-person", "third-person"):
        work = root / key
        work.mkdir()
        project = work / "My Game/Untitled.antproject"
        invoke(work, editor, "--new-project", project, f"--template={key}")
        viewport = render_report(work, editor, "--project", project, "--max-frames", "96")
        assert viewport["skySource"] == "environment"
        assert viewport["lighting"]["photographicCamera"]
        if key == "blank":
            assert viewport["primitives"] == 0 and viewport["lights"] == 2
            continue
        invoke(work, cook, f"--project={project}", f"--stage={work / 'Stage'}",
               f"--report={work / 'receipt.json'}", f"--cache={root / 'Cook'}")
        runtime = work / "Stage/AntRuntime.exe"
        packaged = render_report(work, runtime, "--frames=96", "--resolution=1280x720", "--render-hz=60",
                                 f"--save={work / 'state.json'}")
        for report in (viewport, packaged):
            light, pages = report["lighting"], report["virtualRendering"]
            print(key, report["view"]["target"], light, pages, flush=True)
            assert report["skySource"] == "environment"
            assert light["giProbeCount"] > 0 and light["vsmResidentPages"] > 0
            assert light["screenReflections"] and light["photographicCamera"]
            assert light["temporalHistory"] and light["screenDiffuseStrength"] > 0
            assert light["aoRadius"] > 0 and light["localShadowLights"] > 0
            assert pages["geometryResidentPages"] > 0 and pages["geometrySelectedClusters"] > 0
            assert pages["textureResidentPages"] > 0 and pages["streamFailedPages"] == 0
            passes = {p["name"] for p in report["graph"]["passes"]}
            assert {"Temporal.Resolve", "ScreenOcclusion.Radiance", "Camera.Film",
                    "VirtualGeometry.Select", "VirtualTexture.ClearFeedback"} <= passes
        if key == "third-person":
            low = work / "Overrides.json"
            low.write_text(json.dumps(dict(Version=1, DiffuseGI=False, ScreenReflections=False,
                                           VirtualShadowMaps=False, PhotographicCamera=False)), encoding="utf-8")
            reference = render_report(work, runtime, "--frames=24", "--resolution=1280x720",
                                      f"--render-overrides={low}", f"--save={work / 'control.json'}")
            light = reference["lighting"]
            assert light["giProbeCount"] == light["vsmResidentPages"] == 0
            assert not light["screenReflections"] and not light["photographicCamera"]


def check(root, editor, cook):
    ids = set()
    bad = root / "Unsupported" / "Unknown.antproject"
    invoke(root, editor, "--new-project", bad, "--template=unknown", fail=True)
    assert not bad.parent.exists()
    for key in ("blank", "first-person", "third-person"):
        work = root / key
        work.mkdir()
        project = work / "My Game/Run.antproject"
        if key == "first-person":
            project.parent.mkdir()  # Publication into an existing empty directory.
        invoke(work, editor, "--new-project", project, f"--template={key}")
        scene_file = project.parent / "Content/Scenes/Startup.antscene"
        before = scene_file.read_bytes()
        scene = read(scene_file)
        assert read(project)["Name"] == "Run" and scene["SceneId"] not in ids
        ids.add(scene["SceneId"])
        actors = {a["Label"]: a["Id"] for a in scene["Actors"]}
        invoke(work, editor, "--new-project", project, "--template=blank", fail=True)
        assert scene_file.read_bytes() == before and b"AlderCreek" not in before
        assert (project.parent / "Content/Starter/Block.antmesh").is_file()
        config = read(project.parent / "Config/Rendering.json")
        assert config["Profile"] == "Desktop"
        assert config["LightingPresets"][config["DefaultPreset"]]["UseSceneLights"]
        assert (project.parent / "Content/Starter/Summit.anttex").is_file()
        if key == "blank":
            assert set(actors) == {"Camera", "Sun", "Sky"} and not (project.parent / "Game").exists()
            continue
        third = key == "third-person"
        hud = read(project.parent / "Game/presentation.json")
        assert hud["zones"][0]["scene"] == scene["SceneId"] and hud["showReticle"] != third
        settings = read(project.parent / "Game/gameplay.json")["scenes"][0]
        assert settings["player"] == actors["Player"] and settings["camera"] == actors["Camera"]
        assert settings["id"] == scene["SceneId"] and (settings["cameraDistance"] > 0) == third
        assert (project.parent / "Content/Starter/Kestrel.antmesh").is_file() == third
        play = json.loads(invoke(work, editor, "--project", project, "--smoke-play-viewport"))
        assert play["ok"] and play["documentUnchanged"] and play["repeatedCacheHit"]
        assert play["managedComponents"] == (2 if third else 1)
        assert play["pausedSteps"] == play["runningSteps"] < play["singleStep"] < play["resumedSteps"]
        assert scene_file.read_bytes() == before
        invoke(work, cook, f"--project={project}", f"--stage={work / 'Stage'}",
               f"--report={work / 'receipt.json'}", f"--cache={root / 'Cook'}")
        # Sprint, jump both obstacles and pass under the arch, holding the second jump.
        actual = simulate(work, "lap", 206, [(1, 87), (1, 16), (40, 32), (41, -32),
                                              (100, 32), (155, -87)])
        events = [(e["name"], e["value"]) for e in actual["events"]]
        assert events.count(("LapCompleted", "1")) == 1 and actual["grounded"]
        assert sum(name == "Jumped" for name, _ in events) == 2
        assert actual["position"][0] > 15
        if not third:
            assert actual["position"][:2] == actual["cameraPosition"][:2]
            continue
        assert [pose for name, pose in events if name == "CourierPose"] == [
            "Idle", "Walk", "Run", "Jump", "Run", "Jump", "Idle"]
        record = work / "lap/actions.json"
        assert read(record)["version"] == 2
        for hz in (30, 60, 120):
            result = simulate(work, f"replay{hz}", 206 * hz // 60, hz=hz, replay=record)
            assert result["replayFinished"]
            for field in ("position", "cameraPosition", "heading", "events", "grounded"):
                assert result[field] == actual[field], (field, hz)
        pushed = simulate(work, "push", 118, [(1, 87), (1, 68), (94, -68), (94, -87)])
        crates = pushed["physics"]["bodies"]
        assert len(crates) == 2 and all(body["resident"] and not body["kinematic"] for body in crates)
        assert min(body["position"][1] for body in crates) > 2.7  # First crate started at Y=2.58 m.
        wall = simulate(work, "wall", 147, [(1, 83)])
        assert -7.4 < wall["cameraPosition"][0] < wall["position"][0] < -6.9
        strafe = simulate(work, "strafe", 46, [(1, 68)])
        assert strafe["heading"] == 90 and strafe["yaw"] == 0 and strafe["position"][1] > 2


if __name__ == "__main__":
    executable, cooker, scratch = map(Path, sys.argv[1:4])
    with staged_workspace(scratch, "Games-") as temp:
        verify = check_rendering if sys.argv[4:] == ["--render"] else check
        verify(Path(temp), executable.resolve(), cooker.resolve())
