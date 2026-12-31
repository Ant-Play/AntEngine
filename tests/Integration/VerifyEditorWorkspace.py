"""Read back a real D3D12 editor workspace without touching the user's desktop."""
import hashlib
import json
import re
import sys
import struct
import tempfile
from pathlib import Path

from VerifyGameTemplates import invoke


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def capture(root, editor, project, label, *options, swap=False):
    work = root / label
    work.mkdir()
    path = work / "workspace.ppm"
    args = ["--project", project] if project else []
    output = invoke(work, editor, *args, "--render-hidden",
                    "--rhi=d3d12", "--rhi-validation=required", "--max-frames", "36",
                    "--frame-report", "--window-size=1600x900", f"--window-capture={path}", *options)
    check("RHI validation required and available" in output, "D3D12 validation unavailable")
    check("[Error]" not in output and "D3D12 ERROR" not in output, f"{label} reported an error")
    frame = json.loads(next(line.split("AntRenderFrameReport ", 1)[1] for line in output.splitlines()
                            if "AntRenderFrameReport " in line))
    check(frame["view"]["target"] == ("swapChain" if swap else "editorViewport"), "unexpected render target")
    data = path.read_bytes()
    header = re.match(rb"P6\s+1600\s+900\s+255\r?\n", data)
    check(header and len(data) - header.end() == 1600 * 900 * 3, "invalid workspace capture")
    return frame, data[header.end():]


def stroke(pixels, view, rgb):
    # Sample the rendered scene only. The title, toolbar, right-hand outliner,
    # orientation widget, command palette and status bar do not count.
    color = bytes(rgb)
    rows = {}
    for y in range(155, min(840, view["height"] + 50)):
        begin = y * 1600 * 3
        end = begin + (view["width"] - 12) * 3
        at = pixels.find(color, begin + 86 * 3, end)
        while at >= 0:
            if at % 3 == 0:
                rows.setdefault(y, []).append((at - begin) // 3)
            at = pixels.find(color, at + 1, end)
    return rows


def compare_surface(reference, selected, rows):
    # Derive the interior from the stroke, independent of the camera framing.
    # A blending error can bleach an object even when its boundary looks right.
    different = total = 0
    for y, columns in rows.items():
        if columns[-1] - columns[0] < 30:
            continue
        center = (columns[-1] + columns[0]) // 2
        for x in range(center - 5, center + 6):
            start = 3 * (1600 * y + x)
            total += 1
            if max(abs(reference[start+k] - selected[start+k]) for k in range(3)) > 30:
                different += 1
    check(total > 600 and different < total * .24,
          f"selection changed the lit surface ({different} of {total} interior pixels)")
    return round(different / total, 4)


def verify(root, editor):
    project = root / "Workspace Lab" / "Courtyard.antproject"
    invoke(root, editor, "--new-project", project, "--template=third-person")
    scene = project.parent / "Content/Scenes/Startup.antscene"
    config = project.parent / "Config/Rendering.json"
    lighting_source = config.read_bytes()
    original = hashlib.sha256(scene.read_bytes()).digest()
    level, reference = capture(root, editor, project, "level", "--layout=level", "--screenshot", "--capture-cover")
    cover = project.parent / "Saved/Editor/ProjectCover.png"
    screens = list((project.parent / "Saved/Screenshots").glob("*.png"))
    check(len(screens) == 1 and cover.is_file(), "editor image command did not write its outputs")
    for path in (cover, screens[0]):
        header = path.read_bytes()[:24]
        check(header[:8] == b"\x89PNG\r\n\x1a\n", "editor image is not a PNG")
        w, h = struct.unpack(">II", header[16:24])
        check(min(w, h) > 0, "empty viewport export")
        if path == cover:
            check(max(w, h) <= 1280, "oversize project cover")
        else:
            check((w, h) == (level["view"]["width"], level["view"]["height"]), "screenshot contained editor chrome")
    capture(root, editor, None, "projects", f"--browse-projects={root}", swap=True)
    check(level["editorSelectionDraws"] == 0, "a non-mesh selection submitted an outline pass")
    actor, pixels = capture(root, editor, project, "actor", "--layout=level", "--select-actor=Player")
    check(actor["editorSelectionDraws"] > 1 and actor["lighting"]["temporalHistory"],
          "expected both the skinned mask and the outline pass after temporal resolve")
    amber, blue = (255, 163, 24), (33, 181, 255)
    rows = stroke(pixels, actor["view"], amber)
    check(len(rows) > 100, "missing skinned outline")
    fraction = compare_surface(reference, pixels, rows)
    multi, pixels = capture(root, editor, project, "multi", "--layout=level",
                            "--select-actor=Cargo 1", "--select-actor=Cargo 2")
    for color in (amber, blue):
        check(len(stroke(pixels, multi["view"], color)) > 12, f"missing multi-selection stroke {color}")
    build, _ = capture(root, editor, project, "build", "--layout=build")
    check(build["view"]["width"] < level["view"]["width"] and
          build["view"]["height"] < level["view"]["height"], "missing placement pane or content dock")
    dusk, sunset = capture(root, editor, project, "dusk", "--layout=level", "--lighting", "--lighting-preset=Dusk")
    check(dusk["view"] == level["view"], "lighting mixer displaced the viewport")
    def scene_sample(image):
        return b"".join(image[3 * (y * 1600 + 150):3 * (y * 1600 + 1100)] for y in range(180, 770, 6))
    day, night = scene_sample(reference), scene_sample(sunset)
    check(sum(abs(a-b) for a, b in zip(day, night)) / len(day) > 15, "daylight never changed")
    for label, asset in (("model", "Kestrel.antmesh"), ("material", "Bronze.antmat"), ("texture", "TreadColor.anttex")):
        path = project.parent / "Content/Starter" / asset
        fingerprint = hashlib.sha256(path.read_bytes()).digest()
        frame, image = capture(root, editor, project, label, "--inspect-asset=asset://Game/Starter/" + asset,
                               swap=label == "texture")
        check(not frame["editorSelectionDraws"], "level selection leaked into asset view")
        if label == "model":
            _, image_dusk = capture(root, editor, project, "model-dusk", "--lighting-preset=Dusk",
                                    "--inspect-asset=asset://Game/Starter/" + asset)
            # Ignore the animation clock, header and inspector. Tiny temporal differences are harmless.
            a, b = scene_sample(image), scene_sample(image_dusk)
            check(sum(abs(x-y) for x, y in zip(a, b)) / len(a) < 2, "level lighting leaked into the studio")
        if label != "texture":
            check(frame["primitives"] == 2 and frame["visible"] == 2, "preview subject or studio floor missing")
            light = frame["lighting"]
            check(light["vsmResidentPages"] > 0 and light["vsmRenderedPages"] + light["vsmReusedPages"] > 0,
                  "preview did not render or reuse virtual shadows")
        else:
            check(frame["primitives"] == 0, "level meshes still visible in texture view")
        check(hashlib.sha256(path.read_bytes()).digest() == fingerprint, "preview modified an asset")
    cycle = root / "switch"
    cycle.mkdir()
    assets = ["Kestrel.antmesh", "Bronze.antmat", "TreadColor.anttex", "Cargo.antmesh"]
    log = invoke(cycle, editor, "--project", project, "--render-hidden", "--rhi=d3d12",
                 "--rhi-validation=required", "--max-frames", "220", "--frame-report",
                 "--select-actor=Player", *(f"--smoke-asset=asset://Game/Starter/{a}" for a in assets))
    states = re.findall(r"AssetCheck frame=(\d+) step=(\d+) level=(?:true|false) assets=(\d+)", log)
    check([int(s[1]) for s in states] == [0, 1, 2, 3, 4, 0, 1, 2, 3, 4, 0], "asset cycle was incomplete")
    check(len({s[2] for s in states[::5]}) == 1, "asset residency did not return to baseline")
    final = json.loads(next(line.split("AntRenderFrameReport ", 1)[1]
                            for line in log.splitlines() if "AntRenderFrameReport " in line))
    residency = final["editorScene"]
    check(not residency["preview"] and not residency["levelResident"], "preview session still active")
    check(residency["resumes"] + residency["evictions"] == residency["suspensions"] <= 2,
          "a parked level was lost")
    check(final["primitives"] == actor["primitives"] and final["lights"] == actor["lights"],
          "preview changed the level primitive or light count")
    cache = final["programPipelines"]
    check(cache["hits"] > 0 and cache["entries"] <= 64 and cache["keyBytes"] <= 8 * 1024 * 1024,
          "invalid per-device pipeline reuse counters")
    check(final["editorSelectionDraws"] > 1 and not re.search(r"\[Error\]|D3D12 ERROR", log),
          "level geometry was not restored after the viewer closed")
    check(config.read_bytes() == lighting_source, "previewing lighting changed the project settings")
    check(hashlib.sha256(scene.read_bytes()).digest() == original, "inspection modified the level")
    print(json.dumps(dict(level=level["view"], build=build["view"], changedInterior=fraction,
                          actorDraws=actor["editorSelectionDraws"], multiDraws=multi["editorSelectionDraws"])))


if __name__ == "__main__":
    scratch = Path(sys.argv[2]).resolve()
    with tempfile.TemporaryDirectory(prefix="workspace-render-", dir=scratch) as run:
        verify(Path(run), Path(sys.argv[1]).resolve())
