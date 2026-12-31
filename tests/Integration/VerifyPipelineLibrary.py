"""Exercise cross-process graphics and compute pipeline reuse on a generated project."""
from pathlib import Path
import hashlib
import json
import re
import sys

from VerifyEditorComparison import load_image, mae, require
from VerifyGameTemplates import invoke, staged_workspace


def verify(root, editor):
    project = root / "Library Test" / "Materials.antproject"
    invoke(root, editor, "--new-project", project, "--template=third-person")
    cache = project.parent / "Saved/DerivedData/Pipelines"

    def inputs():
        return {p: hashlib.sha256(p.read_bytes()).digest() for p in project.parent.rglob("*")
                if p.is_file() and set(p.relative_to(project.parent).parts).isdisjoint(("Saved", "Intermediate"))}

    reference = inputs()

    def run(tag, *options):
        folder = root / tag
        folder.mkdir()
        image = folder / "view.ppm"
        log = invoke(folder, editor, "--project", project, "--rhi=d3d12", "--render-hidden",
                     "--rhi-validation=required", "--wait-for-previews", "--frame-report",
                     "--window-size=1280x720", "--editor-fps=120", "--max-frames=120",
                     f"--viewport-capture={image}", *options)
        require("RHI validation required and available" in log and
                all(s not in log for s in ["[Error]", "D3D12 ERROR", "D3D12 CORRUPTION"]), "D3D12 validation")
        frame = next(json.loads(s.split("AntRenderFrameReport ", 1)[1]) for s in log.splitlines()
                     if "AntRenderFrameReport " in s)
        require(frame["visible"] and not frame["virtualRendering"]["streamFailedPages"], "incomplete view")
        starts = re.findall(r"Editor startup mode=direct (.*)", log)
        require(len(starts) == 1, "expected one level startup sample")
        spans = dict((k, float(v)) for k, v in re.findall(r"(\w+)=([0-9.]+)", starts[0]))
        total = spans.pop("totalMs")
        require(set(spans) == {"projectMs", "rendererMs", "prepareMs", "firstDrawMs"} and
                all(t >= 0 for t in spans.values()) and abs(sum(spans.values()) - total) < .01,
                "startup spans must account for the entire time to first present")
        require(reference == inputs(), "project sources changed")
        return load_image(image), log

    def counters(log):
        match = re.search(r"Pipeline library closed hits=(\d+) misses=(\d+) stored=(\d+) rejected=(\d+)", log)
        require(match, "missing pipeline library counters")
        return tuple(map(int, match.groups()))

    baseline, disabled = run("Disabled", "--no-pipeline-library")
    require(not cache.exists() and "Pipeline library opened" not in disabled, "disabled library created data")
    cold, first = run("Cold")
    if "no pipeline library support" in first or "No driver identity" in first:
        print("Native pipeline library unavailable on this device")
        return 77
    hits, misses, stored, rejected = counters(first)
    require(hits == 0 and stored == misses and stored > 0 and rejected == 0, "failed first store")
    paths = list(cache.glob("*.antpso"))
    require(len(paths) == 1, "expected one adapter file")
    path = paths[0]
    source = path.read_bytes()
    stamp = path.stat().st_mtime_ns
    require(source.startswith(b"ANTPSO01"), "unexpected cache format")
    hot, second = run("Loaded")
    used, missed, written, rejected = counters(second)
    require(used > 0 and not rejected and not written and not missed, "warm run did not reuse every PSO")
    require(path.stat().st_mtime_ns == stamp and path.read_bytes() == source, "unmodified cache was rewritten")

    def compare(image):
        require(image[:2] == baseline[:2], "readback size differs")
        error = mae(image[2], baseline[2])
        require(error < .65, f"pipeline library changed viewport image by {error}")
        return round(error, 5)

    # Invalidate only the temporary, generated cache. Never feed corrupted bytes to the driver.
    for tag, damaged in (("Corrupt", source[:-1]+bytes([source[-1] ^ 1])), ("Truncated", b"")):
        path.write_bytes(damaged)
        repaired, log = run(tag)
        hits, _, writes, rejected = counters(log)
        require(not hits and writes and not rejected and "Ignoring incompatible" in log, "stale library accepted")
        require(path.stat().st_size > 80 and path.read_bytes().startswith(b"ANTPSO01"), "no cache repair")
        print(tag, "wrote", writes, "MAE", compare(repaired))
    final, output = run("Reopen")
    require(counters(output)[0] > 0 and counters(output)[1:] == (0,0,0), "repaired cache is not reusable")
    print("stored", stored, "hits", used, "bytes", len(source), "MAE", compare(cold), compare(hot), compare(final))
    return 0


if __name__ == "__main__":
    with staged_workspace(Path(sys.argv[2]), "library-") as scratch:
        sys.exit(verify(scratch, Path(sys.argv[1]).resolve()))
