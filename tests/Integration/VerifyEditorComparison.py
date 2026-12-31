"""Check a frozen editor reference against independent live D3D12 renders."""
import hashlib
import json
from pathlib import Path
import re
import sys

from VerifyGameTemplates import invoke, staged_workspace


def require(value, message):
    if not value:
        raise RuntimeError(message)


def load_image(path):
    data = path.read_bytes()
    header = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\r?\n", data)
    require(header, "invalid editor capture")
    w, h = map(int, header.groups())
    result = data[header.end():]
    require(len(result) == w * h * 3, "truncated editor capture")
    return w, h, result


def render(folder, editor, project, label, count, *args, size=(1280, 720)):
    d = folder / label
    d.mkdir()
    log = invoke(d, editor, "--project", project, "--rhi=d3d12", "--render-hidden",
                 "--rhi-validation=required", "--wait-for-previews", "--frame-report",
                 "--editor-fps=120", f"--window-size={size[0]}x{size[1]}", f"--max-frames={count}",
                 f"--window-capture={d / 'window.ppm'}", f"--viewport-capture={d / 'scene.ppm'}", *args)
    require("[Error]" not in log and "RHI validation required and available" in log, "failed graphics validation")
    report = next(json.loads(line.split("AntRenderFrameReport ")[1]) for line in log.splitlines()
                  if "AntRenderFrameReport " in line)
    require(report["frame"] == count, "unexpected frame count")
    image = load_image(d / 'window.ppm')
    scene = load_image(d / 'scene.ppm')
    require(image[:2] == size and scene[:2] == (report["view"]["width"], report["view"]["height"]),
            "wrong target dimensions")
    return report, image, scene


def patch(image, low, high, top, bottom):
    w, h, data = image
    require(0 <= low < high <= w and 0 <= top < bottom <= h, "bad sample window")
    return b"".join(data[(y*w+low)*3:(y*w+high)*3] for y in range(top, bottom))


def mae(a, b):
    require(len(a) == len(b) and a, "different readback lengths")
    return sum(abs(x-y) for x, y in zip(a, b)) / len(a)


def verify(root, editor):
    project = root / "Time of Day" / "Window.antproject"
    invoke(root, editor, "--new-project", project, "--template=third-person")
    inputs = [project, project.parent / "Content/Scenes/Startup.antscene", project.parent / "Config/Rendering.json"]

    def digest():
        return [hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs]

    before = digest()
    day = render(root, editor, project, "day", 144, "--lighting-preset=Scene")
    dusk = render(root, editor, project, "dusk", 288, "--lighting-preset=Dusk")
    split = render(root, editor, project, "split", 288, "--compare-lighting=Scene", "--lighting-preset=Dusk")
    require(split[0]["editorScene"]["referenceFrame"] == 144, "the wrong image was pinned")
    require(day[0]["editorScene"]["referenceFrame"] == dusk[0]["editorScene"]["referenceFrame"] == 0,
            "reference leaked between renderers")
    require(day[2][:2] == dusk[2][:2] == split[2][:2], "viewport size changed")
    # Sample both halves, excluding tool strips, centre handle and labels.
    view = split[0]["view"]
    require(day[0]["view"] == dusk[0]["view"] == view, "viewport moved across captures")
    # The tool strip and the user's sidebar placement can shift the viewport.
    # Derive both halves from the reported client-pixel rectangle.
    x, y = round(view["x"]), round(view["y"])
    width, height = split[2][:2]
    centre = x + width // 2
    top, bottom = y + 121, y + height - 94
    left = [patch(s[1], x + 30, centre - 23, top, bottom) for s in (day, dusk, split)]
    right = [patch(s[1], centre + 23, x + width - 30, top, bottom) for s in (day, dusk, split)]
    scene = [patch(s[2], 30, width//2 - 23, top - y, bottom - y) for s in (day, dusk, split)]
    metrics = dict(reference=mae(left[0], left[2]), live=mae(right[1], right[2]),
                   clean=mae(scene[1], scene[2]), contrast=mae(left[0], left[1]))
    print(json.dumps(metrics))
    require(metrics["contrast"] > 9 and mae(right[0], right[1]) > 9, "presets are visually indistinguishable")
    require(metrics["reference"] < .65, "left image does not match the pinned reference")
    require(metrics["live"] < 2.5, "right image is not live")
    require(metrics["clean"] < 2.5, "editor overlay leaked into exported scene")
    require(digest() == before, "comparing lights modified project sources")


if __name__ == "__main__":
    with staged_workspace(Path(sys.argv[2]), "reference-wipe-") as output:
        verify(output, Path(sys.argv[1]).resolve())
