"""Change the client size of a private hidden player and verify each swap-chain readback."""
import argparse
import ctypes
from ctypes import wintypes
import json
from pathlib import Path
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from PrepareArt import digest, environment, hidden_process, write_json
from VerifyTown import path_for, ppm, runtime_result
from VerifyWindowResize import Windows

# Start and finish at the same size. Capture after each size has had time to settle.
SIZES = [(1920, 1080), (3840, 2160), (1920, 1080), (2560, 1440), (3840, 2160), (1920, 1080)]
STEP = 40


def change_client(windows, process, size):
    api = windows.api
    hwnd = windows.find_game_window(process.pid, include_hidden=True)
    if (not hwnd or process.poll() is not None or windows.pid(hwnd) != process.pid
            or api.IsWindowVisible(hwnd)):
        raise RuntimeError("Expected a hidden window belonging to the current test player")
    client, outer = wintypes.RECT(), wintypes.RECT()
    if not api.GetClientRect(hwnd, ctypes.byref(client)) or not api.GetWindowRect(hwnd, ctypes.byref(outer)):
        raise ctypes.WinError(ctypes.get_last_error())
    width = size[0] + (outer.right - outer.left) - (client.right - client.left)
    height = size[1] + (outer.bottom - outer.top) - (client.bottom - client.top)
    # NOSENDCHANGING is deliberately absent. Exercise the real WM_SIZE delivery.
    flags = 0x0002 | 0x0004 | 0x0010 | 0x0200  # NOMOVE, NOZORDER, NOACTIVATE, NOOWNERZORDER
    if not api.SetWindowPos(hwnd, None, 0, 0, width, height, flags):
        raise ctypes.WinError(ctypes.get_last_error())
    if api.IsWindowVisible(hwnd):
        raise RuntimeError("Unexpected visibility change")
    if not api.GetClientRect(hwnd, ctypes.byref(client)):
        raise ctypes.WinError(ctypes.get_last_error())
    # Windows limits the outer tracking size of a decorated window. On a 4K
    # desktop the resulting client can be slightly shorter than 2160.
    actual = (client.right - client.left, client.bottom - client.top)
    if actual != size and not (size == (3840, 2160) and actual[0] == 3840 and 2064 <= actual[1] < 2160):
        raise ValueError(f"Requested {size}, got unexpected client {actual}")
    return actual


def check(stage, work):
    work.mkdir(exist_ok=False, parents=True)
    windows = Windows()
    for f in (windows.api.GetWindowRect, windows.api.GetClientRect):
        f.argtypes = (wintypes.HWND, ctypes.POINTER(wintypes.RECT))
        f.restype = wintypes.BOOL
    captures = list(range(STEP, STEP * len(SIZES) + 1, STEP))
    write_json(work / "settings.json", {"version": 1, "volume": 0})
    trace = work / "timing.json"
    log = work / "console.log"
    cmd = [stage / "AntRuntime.exe", "--render-hidden", "--rhi=d3d12", "--rhi-validation=required",
           "--pace-render", "--render-hz=60", "--wait-regions", "--resolution=1920x1080",
           "--frames=" + str(captures[-1]), "--capture-frames=" + ",".join(map(str, captures)),
           "--frame-capture=" + str(work / "town.ppm"), "--timings=" + str(trace),
           "--log=" + str(work / "game.log"), "--save=" + str(work / "save.json")]
    clients = [SIZES[0]]
    with log.open("wb") as output, subprocess.Popen(
            cmd, cwd=work, env=environment(work), stdout=output, stderr=subprocess.STDOUT,
            **hidden_process()) as child:
        try:
            for i, frame in enumerate(captures[:-1]):
                deadline = time.monotonic() + 90
                while not path_for(work, frame, captures[-1]).is_file():
                    if child.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError(f"Missing frame {frame}. See {log}")
                    time.sleep(.015)
                clients.append(change_client(windows, child, SIZES[i + 1]))
            if child.wait(timeout=90) != 0:
                raise RuntimeError(f"Resize failed. See {log}")
        finally:
            if child.poll() is None:
                child.terminate()
    state = runtime_result(log)
    timing = json.loads(trace.read_bytes())
    stats = timing["resize"]
    if (not state["success"] or state["presented"] != captures[-1] or not timing["success"]
            or timing["droppedAdditiveRegionChanges"] or stats["applied"] < len(SIZES) - 1):
        raise RuntimeError(f"Incomplete resize sequence. See {trace}")
    observations = []
    for frame, expected in zip(captures, clients, strict=True):
        path = path_for(work, frame, captures[-1])
        w, h, pixels = ppm(path)
        if (w, h) != expected or len(set(pixels[::149])) < 16:
            raise ValueError(f"Invalid readback at {frame}, expected {expected}, got {w} by {h}")
        observations.append(dict(frame=frame, width=w, height=h, sha256=digest(path)))
    proof = dict(manifest=digest(stage / "Manifest.json"), exe=digest(stage / "AntRuntime.exe"),
                 hidden=True, submitted=state["presented"], requested=SIZES, clients=clients,
                 resize=stats, readbacks=observations)
    write_json(work / "resize.json", proof)
    print("Validated", stats["applied"], "resizes and", len(observations), "readbacks")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    check(args.stage.resolve(strict=True), args.work.resolve())
