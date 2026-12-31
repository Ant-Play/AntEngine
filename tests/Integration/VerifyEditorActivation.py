"""Exercise the real browser, loading screen and first level in one hidden window."""
import hashlib
from pathlib import Path
import re
import sys

from VerifyEditorComparison import load_image, mae, require
from VerifyGameTemplates import invoke, staged_workspace


def verify(folder, editor):
    project = folder / "Editor Open" / "Flight.antproject"
    invoke(folder, editor, "--new-project", project, "--template=third-person")

    def sources():
        paths = [project, *sorted((project.parent / "Content").rglob("*")),
                 *sorted((project.parent / "Config").rglob("*"))]
        return {p: hashlib.sha256(p.read_bytes()).digest() for p in paths if p.is_file()}

    before = sources()
    total = 96
    for w, h in ((960, 540), (1600, 900)):
        run = folder / str(w)
        run.mkdir()
        opening = run / "opening.ppm"
        level = run / "level.ppm"
        log = invoke(run, editor, "--render-hidden", "--rhi=d3d12", "--rhi-validation=required",
                     f"--max-frames={total}", f"--window-size={w}x{h}",
                     f"--smoke-open-project={project}", f"--loading-capture={opening}",
                     f"--window-capture={level}")
        require("RHI validation required and available" in log and "[Error]" not in log,
                "activation failed validation")
        require("AntEditor project browser ready" in log and "AntEditor panels registered" in log,
                "did not transition from the project browser")
        stages = re.search(r"loadingFrames=(\d+) indexed=(\d+) imported=(\d+) cancelled=false", log)
        final = re.search(r"Project scene rendered frames=(\d+) presented=(\d+)", log)
        require(stages and final, "incomplete launcher telemetry")
        startup = re.findall(r"Editor startup mode=(\w+) (.*)", log)
        require(len(startup) == 1 and startup[0][0] == "browser", "expected a single browser-to-level sample")
        times = {k: float(v) for k, v in re.findall(r"(\w+)=([0-9.]+)", startup[0][1])}
        require(times["projectMs"] > 0 and times["rendererMs"] > 0 and times["firstDrawMs"] > 0 and
                abs(sum(times[k] for k in ("projectMs", "rendererMs", "prepareMs", "firstDrawMs")) -
                    times["totalMs"]) < .01, "browser startup sample missed or repeated a stage")
        pending, scanned, loaded = map(int, stages.groups())
        frames, presented = map(int, final.groups())
        require(0 < pending and 40 <= loaded <= scanned, "missing project load progress")
        require(frames == presented and frames >= 2 and 1 + pending + frames == total,
                "launcher lost or double-counted a frame")
        a = load_image(opening)
        b = load_image(level)
        require(a[:2] == b[:2] == (w, h), "unexpected window size")
        require(all(max(image[2]) - min(image[2]) > 120 for image in (a, b)), "blank image")
        require(mae(a[2], b[2]) > 15, "the level did not replace the loading screen")
        require(before == sources(), "opening a project changed its saved sources")
        print(f"{w}x{h} indexed={scanned} imported={loaded} loading={pending} level={frames}")


if __name__ == "__main__":
    with staged_workspace(Path(sys.argv[2]), "activate-editor-") as scratch:
        verify(scratch, Path(sys.argv[1]).resolve())
