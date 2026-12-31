"""Verify asynchronous C# inspection and Play against a real generated game."""
import csv
import hashlib
import json
from pathlib import Path
import sys

from VerifyGameTemplates import invoke, staged_workspace


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def verify(root, editor):
    project = root / "New game" / "Capture.antproject"
    invoke(root, editor, "--new-project", project, "--template=third-person")
    script = project.parent / "Game/Starter.cs"
    source = script.read_bytes()
    scene = project.parent / "Content/Scenes/Startup.antscene"
    baseline = hashlib.sha256(scene.read_bytes()).hexdigest()

    def run(name, *args, fail=False):
        folder = root / name
        folder.mkdir()
        dest = folder / "timing.csv"
        cycling = "--smoke-play-cycle" in args
        frames = 540 if cycling else 300
        log = invoke(folder, editor, "--project", project, "--render-hidden", "--rhi=d3d12",
                     "--rhi-validation=required", f"--max-frames={frames}", "--editor-fps=60",
                     f"--editor-profile={dest}", "--window-size=1280x720", *args, fail=fail)
        require("D3D12 ERROR" not in log and "D3D12 CORRUPTION" not in log, "validation error")
        require(hashlib.sha256(scene.read_bytes()).hexdigest() == baseline, "saved level changed")
        if fail or ("--play-in-viewport" not in args and not cycling):
            require("Play runtime prepared" not in log and "Viewport activation" not in log,
                    "inspection or a failed build attempted to start gameplay")
        if fail:
            require("Managed types could not be refreshed" in log and "Viewport Play ready" not in log,
                    "failed compilation must reject Play")
            return
        require("RHI validation required and available" in log, "no RHI validation")
        with dest.open("r", encoding="utf8", newline="") as stream:
            rows = list(csv.DictReader(stream))
        require(len(rows) == frames and all(r["previewFailed"] == "0" for r in rows), "incomplete render")
        first, last = rows[0], rows[-1]
        require(last["managedPending"] == "0", "managed build never finished")
        print(name, "panel", first["panelsMs"], "job", last["managedBuildMs"],
              "cached", last["managedCacheHit"], "view", last["view"])
        if cycling:
            require(log.count("Play runtime prepared") <= 1 and log.count("Viewport activation") == 3,
                    "runtime startup was repeated or a Play used a different activation path")
            require(log.count("PlayCheck restored=") == 3 and log.count("Viewport Play ready managed=2") == 3,
                    "expected three complete gameplay activations")
            report = next(json.loads(line.split("AntRenderFrameReport ", 1)[1])
                          for line in log.splitlines() if "AntRenderFrameReport " in line)
            state = report["editorScene"]
            require(not state["levelResident"] and state["suspensions"] == state["resumes"] + state["evictions"],
                    "leaked the suspended authoring renderer")
            active = [i for i, row in enumerate(rows) if row["view"] == "Play"]
            require(len(active) == 180 and rows[-1]["view"] == "Level", "unexpected gameplay frame count")
            starts = [i for i in active if rows[i-1]["view"] != "Play"]
            require(len(starts) == 3 and all(rows[i+60]["view"] == "Level" for i in starts),
                    "missing or delayed return to level")
            if state["resumes"] == 3:
                require(all(int(rows[i]["residentMeshes"]) > 0 for i in starts), "no compatible meshes reused")
                require(all(rows[i+60]["meshBytes"] == "0" for i in starts), "level reuploaded on return")
            print("PlayCheck", state, "startup ms", [rows[i]["intervalMs"] for i in starts])
        elif "--play-in-viewport" in args:
            require("Viewport Play ready managed=2" in log and last["view"] == "Play", "game never activated")
            require(all(r["view"] in ("PreparingPlay", "Play") for r in rows), "unexpected view")
        else:
            require(first["managedPending"] == "1" and first["managedCacheHit"] == "",
                    "inspector did not return before the managed build was consumed")
        return last

    cold = run("cold", "--select-actor=Player")
    require(cold["managedCacheHit"] == "0" and float(cold["managedBuildMs"]) > 0, "expected a fresh build")
    cache = project.parent / "Saved/DerivedData/Cook/Managed"
    current = cache / "Starter.last-good.current"
    before = current.read_bytes()
    warm = run("warm", "--select-actor=Player")
    require(warm["managedCacheHit"] == "1" and current.read_bytes() == before, "cache was not reused")
    script.write_bytes(source + b"\n#error managed inspection probe\n")
    invalid = run("invalid", "--select-actor=Player")
    require(invalid["managedCacheHit"] == "" and float(invalid["managedBuildMs"]) > 0,
            "a failed publish looked successful")
    run("rejected", "--play-in-viewport", fail=True)
    require(current.read_bytes() == before, "a failed build replaced the prior generation")
    script.write_bytes(source + b"\n// changed source for playback\n")
    rebuilt = run("rebuild", "--play-in-viewport")
    require(rebuilt["managedCacheHit"] == "0" and current.read_bytes() != before, "changed script not rebuilt")
    require(run("replay", "--play-in-viewport")["managedCacheHit"] == "1", "Play did not reuse its build")
    run("roundtrip", "--smoke-play-cycle", "--frame-report", "--select-actor=Player", "--performance=loading")


if __name__ == "__main__":
    with staged_workspace(Path(sys.argv[2]), "editor-managed-") as folder:
        verify(folder, Path(sys.argv[1]).resolve())
