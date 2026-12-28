"""Test F6 on a dedicated, never-shown player. No global input or foreground window."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from PrepareArt import environment, hidden_process, digest, write_json
from VerifyTown import runtime_result, path_for, ppm, save_png
from VerifyWindowResize import Windows


def check(stage, work):
    work.mkdir(exist_ok=False, parents=True)
    windows = Windows()
    log = work / "console.log"
    timings = work / "timing.json"
    records = []
    write_json(work / "settings.json", {"version": 1, "volume": 0})
    names = ["afternoon", "blue-hour", "afternoon", "blue-hour", "afternoon"]
    step = 112
    end = len(names) * step
    args = [stage / "AntRuntime.exe", "--render-hidden", "--rhi=d3d12", "--rhi-validation=required",
            "--resolution=1920x1080", "--wait-regions", "--photo-mode", "--render-hz=60", "--pace-render",
            "--frames=" + str(end), "--timings=" + str(timings), "--save=" + str(work / "slot.json"),
            "--log=" + str(work / "game.log"), "--frame-capture=" + str(work / "town.ppm"),
            "--capture-frames=" + ",".join(str(i) for i in range(step, end + 1, step))]
    with log.open("wb") as output, subprocess.Popen(
            args, cwd=work, env=environment(work), stdout=output, stderr=subprocess.STDOUT,
            **hidden_process()) as child:
        try:
            for frame in range(step, end, step):
                deadline = time.monotonic() + 100.
                while not path_for(work, frame, end).is_file():
                    if child.poll() is not None or time.monotonic() >= deadline:
                        raise RuntimeError(f"Missing capture at {frame}")
                    time.sleep(.025)
                handle = windows.find_game_window(child.pid, include_hidden=True)
                for msg, key_data in ((0x100, 0x00400001), (0x101, 0xC0400001)):
                    if (not handle or child.poll() is not None or windows.pid(handle) != child.pid
                            or windows.api.IsWindowVisible(handle)):
                        raise RuntimeError("Expected a hidden window for the test process")
                    if not windows.api.PostMessageW(handle, msg, 0x75, key_data):
                        raise RuntimeError("F6 test message failed")
            if child.wait(timeout=100):
                raise RuntimeError(f"Player failed. See {log}")
        finally:
            if child.poll() is None:
                child.terminate()
    state = runtime_result(log)
    trace = json.loads(timings.read_bytes())
    changes = trace["renderFeatures"]["lightingPresets"]
    if (not trace["success"] or state["presented"] != end or not state["success"]
            or [item["preset"] for item in changes] != names):
        raise ValueError(f"Incomplete preset changes {changes}")
    rows = trace["renderFeatures"]["frames"]
    if len(rows) != end or any(r["virtualResources"]["streamFailedPages"] for r in rows):
        raise ValueError("Incomplete page or frame data")
    direct = {f["localLights"]["directSubmitted"] for f in rows}
    if (len(direct) != 1 or 0 in direct
            or any(r["localLights"]["directSubmitted"] != r["gi"]["localLightCount"] for r in rows)):
        raise ValueError("Light count changed during a preset switch")
    for i, item in enumerate(changes):
        frame = (i + 1) * step
        first = item["frame"]
        if first <= i * step or first >= frame or not rows[frame - 1]["temporal"]["validHistory"]:
            raise ValueError("Preset failed to settle")
        width, height, data = ppm(path_for(work, frame, end))
        if (width, height) != (1920, 1080):
            raise ValueError("Unexpected size")
        png = work / f"{frame}-{item['preset']}.png"
        save_png(png, width, height, data)
        # A median would ignore a small number of unstable highlights. Include
        # the whole frame instead and compare the margin between the two looks.
        records.append(dict(start=first, preset=item["preset"], frame=frame,
                            average=sum(data) / len(data), image=digest(png)))
    values = [r["average"] for r in records]
    if min(values[::2]) - max(values[1::2]) < 3:
        raise ValueError(f"Little or no visual response to the key {values}")
    write_json(work / "switches.json", dict(manifest=digest(stage/"Manifest.json"), player=digest(stage/"AntRuntime.exe"),
               presented=end, lights=direct.pop(), landmarks=records))
    print("F6", [(item["start"], item["preset"], round(item["average"], 2)) for item in records])


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage", type=Path, required=True)
    p.add_argument("--work", type=Path, required=True)
    opts = p.parse_args()
    check(opts.stage.resolve(strict=True), opts.work.resolve())
