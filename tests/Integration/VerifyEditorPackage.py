"""Exercise the same package queue and validation job used by the File menu."""
import hashlib
import json
from pathlib import Path
import sys

from VerifyGameTemplates import invoke, staged_workspace


def check(value, message):
    if not value:
        raise RuntimeError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def get_result(output, prefix):
    return next(json.loads(row[len(prefix):]) for row in output.splitlines() if row.startswith(prefix))


def verify(folder, editor):
    project = folder / "Lab project" / "Ready.antproject"
    invoke(folder, editor, "--new-project", project, "--template=third-person")
    entry = json.loads(project.read_bytes())["StartupScene"]
    level = project.parent / "Content" / entry.removeprefix("asset://Game/")
    sources = [project, level, project.parent / "Game/gameplay.json"]
    before = [digest(path) for path in sources]
    previous = {}
    counts = []
    for i in range(2):
        out = invoke(folder, editor, "--project", project, f"--package-level={level}")
        record = get_result(out, "AntEditorPackageResult ")
        check(record["success"] and record["phase"] == "Completed" and record["runtime"]["validatedOnly"],
              "the package action must validate the output without starting a game")
        stage = Path(record["stage"]).resolve(strict=True)
        check(stage.parent.parent == project.parent / "Saved/Builds/Windows" and stage.name == "Game",
              "unexpected build destination")
        check(stage not in previous and record["scene"] == entry, "the build did not get a unique output")
        check((stage.parent / "Validation.log").is_file() and (stage.parent / "Cook.log").is_file(),
              "missing tool log")
        report = json.loads((stage.parent / "BuildReport.json").read_bytes())
        check(report["StartupScene"] == entry and len(report["Assets"]) == record["assets"],
              "build metadata mismatch")
        for asset in report["Assets"]:
            target = (stage / asset["StagedPath"]).resolve(strict=True)
            check(target.is_relative_to(stage) and digest(target) == asset["StagedSha256"],
                  f"staged data mismatch {asset['LogicalPath']}")
        check(digest(stage / "AntRuntime.exe") == digest(editor.parent / "AntRuntime.exe"), "wrong runtime")
        previous[stage] = digest(stage / "Manifest.json")
        counts.append([record["assets"], record["cacheHits"]])
        if i == 0:
            continue
        out = invoke(folder, stage / "AntRuntime.exe", "--rhi=d3d12", "--render-hidden",
                     "--rhi-validation=required", "--frames=90", "--render-hz=60",
                     "--resolution=1280x720", "--frame-report")
        game = get_result(out, "AntRuntimeResult ")
        image = get_result(out, "AntRenderFrameReport ")
        check(game["success"] and not game["validatedOnly"] and game["gameplay"]["fixedSteps"] == 90,
              "the packaged C# game did not run")
        check(image["frame"] == 90 and image["visible"] >= 10 and image["lighting"]["vsmResidentPages"] > 0,
              "missing geometry or virtual shadows in the standalone game")
        check("RHI validation required and available" in out and "[Error]" not in out, "D3D12 validation failed")
    for stage, manifest in previous.items():
        check(digest(stage / "Manifest.json") == manifest, "a repeated build changed the previous output")
    check(before == [digest(path) for path in sources], "package job changed an authored file")
    print(json.dumps(dict(cooks=counts, actorCount=game["actors"], visible=image["visible"],
                          frames=image["frame"], builds=len(previous))))


if __name__ == "__main__":
    with staged_workspace(Path(sys.argv[2]), "windows-package-") as root:
        verify(root, Path(sys.argv[1]).resolve())
