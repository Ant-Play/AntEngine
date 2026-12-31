"""Compare a continuously rendered editor world with two asset tab round trips."""
import csv
import hashlib
import json
from pathlib import Path
import re
import sys

from VerifyGameTemplates import invoke, staged_workspace


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def verify(folder, editor):
    project = folder / "Counterpart/Studio.antproject"
    invoke(folder, editor, "--new-project", project, "--template=third-person")
    sources = [project, project.parent / "Content/Scenes/Startup.antscene",
               project.parent / "Config/Rendering.json", project.parent / "Content/Starter/Bronze.antmat"]

    def hashes():
        return {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in sources}

    baseline = hashes()
    control = None
    for label in ("level", "discard", "resume"):
        d = folder / label
        d.mkdir()
        profile = d / "events.csv"
        image = d / "scene.ppm"
        args = ["--project", project, "--render-hidden", "--rhi=d3d12", "--rhi-validation=required",
                "--window-size=1280x720", "--max-frames=360", "--frame-report", "--editor-fps=120",
                "--wait-for-previews", "--select-actor=Player", "--lighting-preset=Dusk",
                f"--editor-profile={profile}", f"--viewport-capture={image}"]
        if label != "level":
            args += ["--smoke-asset-once"]
            args += [f"--smoke-asset=asset://Game/Starter/{p}" for p in
                     ("Kestrel.antmesh", "Bronze.antmat", "TreadColor.anttex", "Cargo.antmesh")]
        if label == "discard":
            args.append("--no-editor-level-cache")
        log = invoke(d, editor, *args)
        check("RHI validation required and available" in log and "D3D12 ERROR" not in log and
              "[Error]" not in log, "D3D12 validation error")
        frame = next(json.loads(line.split("AntRenderFrameReport ", 1)[1]) for line in log.splitlines()
                     if "AntRenderFrameReport " in line)
        check(frame["frame"] == 360 and frame["editorSelectionDraws"] > 1, "missing player outline")
        state = frame["editorScene"]
        check(not state["preview"] and not state["levelResident"], "unexpected dormant scene")
        with profile.open(encoding="utf8", newline="") as stream:
            rows = list(csv.DictReader(stream))
        check(len(rows) == 360 and all(r["previewPending"] == "0" and r["previewFailed"] == "0"
                                        for r in rows[-60:]), "preview builds not settled")
        if label != "level":
            check(len(re.findall(r"AssetCheck frame=", log)) == 6, "expected one preview cycle")
            check(rows[100]["view"] == "Level" and rows[99]["view"] == "Mesh", "incorrect return frame")
            check(state["suspensions"] == state["resumes"] + state["evictions"] <= 1, "bad cache accounting")
            if label == "discard":
                check(not state["suspensions"] and int(rows[100]["meshBytes"]) > 0,
                      "control did not reconstruct the level")
            else:
                # A device may decline retention under actual memory pressure.
                if state["resumes"]:
                    check(rows[100]["meshBytes"] == "0" and rows[100]["textureBytes"] == "0",
                          "unchanged scene resources uploaded after returning")
                else:
                    check(int(rows[19]["budgetBytes"]) - int(rows[19]["localBytes"]) <
                          max(512 * 1024**2, int(rows[19]["budgetBytes"]) // 8) or state["evictions"],
                          "a level with sufficient memory was not restored")
        data = image.read_bytes()
        head = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\r?\n", data)
        check(head is not None, "missing editor viewport")
        size = tuple(map(int, head.groups()))
        pixels = data[head.end():]
        check(len(pixels) == size[0] * size[1] * 3, "incomplete surface")
        scene = (size, frame["visible"], frame["primitives"], frame["surfaceTriangles"], frame["lights"])
        if control is None:
            control = scene, pixels
        else:
            check(control[0] == scene, "the level changed shape after previewing assets")
            delta = bytes(abs(x - y) for x, y in zip(control[1], pixels))
            mae = sum(delta) / len(delta)
            large = sum(channel > 12 for channel in delta) / len(delta)
            print(label, "MAE", round(mae, 5), "large", round(large, 6), "resume count", state["resumes"])
            check(mae < .65 and large < .01, "returning to the level changed its converged image")
        check(hashes() == baseline, "asset previews changed project files")


if __name__ == "__main__":
    with staged_workspace(Path(sys.argv[2]), "editor-residency-") as root:
        verify(root, Path(sys.argv[1]).resolve())
