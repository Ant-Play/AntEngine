"""Back the editor performance graph with native D3D12 timestamp data."""
import csv
import hashlib
import json
import math
import shutil
import tempfile
from pathlib import Path
import sys

from VerifyGameTemplates import invoke, staged_workspace


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def verify(root, editor):
    project = root / "Profiling" / "Timer.antproject"
    invoke(root, editor, "--new-project", project, "--template=third-person")
    output = root / "Timings" / "Frame times.csv"
    viewport = root / "Editor.ppm"
    args = [editor, "--project", project, "--render-hidden", "--rhi=d3d12", "--rhi-validation=required",
            "--max-frames", "180", f"--editor-profile={output}", "--editor-fps=60", "--performance",
            "--smoke-asset=asset://Game/Starter/Kestrel.antmesh",
            "--smoke-asset=asset://Game/Starter/Bronze.antmat",
            "--smoke-asset=asset://Game/Starter/TreadColor.anttex", f"--window-capture={viewport}"]
    log = invoke(root, *args)
    check("[Error]" not in log and "RHI validation required and available" in log, "validation error")
    with output.open(encoding="utf-8", newline="") as handle:
        rows = list(csv.DictReader(handle))
    check([int(row["frame"]) for row in rows] == list(range(1, 181)), "missing presentation")
    check(all(int(a["fence"]) < int(b["fence"]) for a, b in zip(rows, rows[1:])), "out of order fences")
    check(all(row["limitHz"] == "60" for row in rows) and not rows[0]["intervalMs"], "invalid pacing metadata")
    check({row["view"] for row in rows} == {"Level", "Mesh", "Material", "Texture"}, "wrong view classification")
    for row in rows:
        timing = [float(row[key]) for key in ("renderMs", "recordMs", "presentMs", "pacingMs", "gpuMs", "topPassMs")]
        check(all(math.isfinite(t) and t >= 0 for t in timing), f"bad frame timing {row}")
        check(timing[-2] > 0 and row["topPass"] and row["truncated"] == "0", "missing GPU timestamp range")
        for key in ("panelsMs", "acquireMs", "buildMs", "topRecordMs", "textureUploadMs", "meshUploadMs"):
            check(math.isfinite(float(row[key])) and float(row[key]) >= 0, f"missing {key} in {row}")
        check(row["topRecord"] and int(row["poolAllocations"]) >= 0, "missing command recording detail")
    before = hashlib.sha256(output.read_bytes()).digest()
    invoke(root, editor, "--project", project, "--render-hidden", "--rhi=d3d12",
           "--max-frames", "4", f"--editor-profile={output}", fail=True)
    check(hashlib.sha256(output.read_bytes()).digest() == before, "an existing profile was overwritten")
    check(viewport.read_bytes().startswith(b"P6"), "missing performance overlay capture")
    print(f"Validated {len(rows)} CPU and GPU samples across four views.")
    # Toggle only the stationary fallback depth pass. First frames after each
    # disabled block must rebuild, even with the same scene and device.
    baseline = {}
    geometry = None
    for label, extra in (("uncached", "--no-editor-shadow-cache"), ("cached", "--compare-editor-shadows")):
        data = root / f"{label}.csv"
        picture = root / f"{label}.ppm"
        out = invoke(root, editor, "--project", project, "--render-hidden", "--rhi=d3d12",
                     "--rhi-validation=required", "--max-frames", "240", "--editor-fps=60",
                     f"--editor-profile={data}", f"--window-capture={picture}", "--window-size=1280x720",
                     f"--viewport-capture={root / (label + '-viewport.ppm')}", "--frame-report",
                     "--wait-for-previews", extra)
        report = next(json.loads(row.split("AntRenderFrameReport ", 1)[1]) for row in out.splitlines()
                      if "AntRenderFrameReport " in row)
        (root / f"{label}.json").write_text(json.dumps(report, indent=1), encoding="utf-8")
        check("[Error]" not in out and "D3D12 ERROR" not in out, "stationary shadow validation failed")
        with data.open(encoding="utf-8", newline="") as stream:
            depth = list(csv.DictReader(stream))
        check(len(depth) == 240 and depth[-1]["previewFailed"] == "0", "incomplete depth run")
        check(report["frame"] == 240 and report["view"]["target"] == "editorViewport", "wrong depth capture")
        print(label, {k: depth[-1][k] for k in ("triangles", "previewReady", "previewPending", "depthReused")})
        check(depth[-1]["previewPending"] == "0", "third-person geometry is still streaming")
        current = tuple(depth[-1][k] for k in ("triangles", "previewReady", "previewPending", "previewFailed"))
        check(all(tuple(r[k] for k in ("triangles", "previewReady", "previewPending", "previewFailed")) == current
                  for r in depth[-60:]), "scene changed during the final comparison block")
        if label == "uncached":
            geometry = current
            check(all(r["depthReused"] == "0" for r in depth), "control unexpectedly reused shadow data")
        else:
            check(geometry == current, "the two shadow runs used different scene geometry")
            check(all(r["depthReused"] == "0" for r in depth[:61] + depth[120:181]), "stale cache reuse")
            check(any(r["depthReused"] == "1" for r in depth[181:]), "no submitted shadow was reused")
        # Preserve the full-window gate and independently compare the rendered
        # scene. Panel changes must not mask an error or dilute the viewport mean.
        errors = []
        for target, source, width, height in (
                ("window", picture, 1280, 720),
                ("scene", root / f"{label}-viewport.ppm", report["view"]["width"], report["view"]["height"])):
            image = source.read_bytes().split(b"\n", 3)[-1]
            check(len(image) == width * height * 3, f"wrong {target} readback")
            if label == "uncached":
                baseline[target] = width, height, image
                continue
            w, h, control = baseline[target]
            check((w, h) == (width, height), f"different {target} sizes")
            delta = bytes(abs(a - b) for a, b in zip(control, image))
            mae = sum(delta) / len(delta)
            large = sum(d > 12 for d in delta) / len(delta)
            print(f"Compared {target} at {width}x{height}, MAE {mae:.6f}, fraction above 12 {large:.6f}")
            if not (mae < .65 and large < .01):
                errors.append(f"unstable depth image in {target}, MAE {mae}, fraction above 12 {large}")
        check(not errors, " / ".join(errors))


if __name__ == "__main__":
    with staged_workspace(Path(sys.argv[2]), "frame-timing-") as scratch:
        try:
            verify(scratch, Path(sys.argv[1]).resolve())
        except Exception:
            evidence = Path(tempfile.mkdtemp(prefix="depth-mismatch-", dir=scratch.parent))
            print(f"Frame timing diagnostics retained in {evidence}")
            for mask in ("*.ppm", "*.csv", "*.json", "Timings/*.csv"):
                for sample in scratch.glob(mask):
                    shutil.copyfile(sample, evidence / sample.name)
            raise
