"""Wall-clock tour of an unmodified shipping package, with targeted resize and bounded memory sampling."""

import argparse
import ctypes as C
from ctypes import wintypes as W
import json
import os
from pathlib import Path
import statistics
import subprocess
import sys
import time


class Memory(C.Structure):
    _fields_ = [
        ("cb", W.DWORD),
        ("pageFaults", W.DWORD),
        ("peakWorking", C.c_size_t),
        ("working", C.c_size_t),
        ("peakPaged", C.c_size_t),
        ("paged", C.c_size_t),
        ("peakNonPaged", C.c_size_t),
        ("nonPaged", C.c_size_t),
        ("pageFile", C.c_size_t),
        ("peakPageFile", C.c_size_t),
        ("private", C.c_size_t),
    ]


def process_memory(handle):
    data = Memory()
    data.cb = C.sizeof(data)
    count = W.DWORD()
    kernel = C.WinDLL("kernel32", use_last_error=True)
    if not kernel.K32GetProcessMemoryInfo(W.HANDLE(handle), C.byref(data), data.cb):
        raise C.WinError(C.get_last_error())
    if not kernel.GetProcessHandleCount(W.HANDLE(handle), C.byref(count)):
        raise C.WinError(C.get_last_error())
    return {
        "workingBytes": data.working,
        "peakWorkingBytes": data.peakWorking,
        "privateBytes": data.private,
        "handles": count.value,
    }


def window_for(pid):
    user = C.WinDLL("user32", use_last_error=True)
    callback = C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    windows = []

    @callback
    def visit(hwnd, _):
        owner = W.DWORD()
        user.GetWindowThreadProcessId(hwnd, C.byref(owner))
        if owner.value == pid:
            buf = C.create_unicode_buffer(256)
            user.GetWindowTextW(hwnd, buf, len(buf))
            if buf.value == "AntRuntime":
                windows.append(hwnd)
        return True

    user.EnumWindows(visit, 0)
    return windows[0] if windows else None


def memory_trend(samples):
    """Compare process private bytes in like-sized windows after initial runtime warmup."""
    elapsed = samples[-1]["seconds"]
    if elapsed < 15 * 60:
        return {"available": False, "reason": "requires at least fifteen real minutes"}

    def median(start, end):
        values = [row["privateBytes"] for row in samples if start <= row["seconds"] <= end]
        if len(values) < 5:
            raise ValueError("insufficient process memory samples")
        return int(statistics.median(values))

    warm = median(5 * 60, 10 * 60)
    tail = median(elapsed - 5 * 60, elapsed)
    budget = 64 * 1024 * 1024
    return {
        "available": True,
        "warmWindowSeconds": [300, 600],
        "tailWindowSeconds": [elapsed - 300, elapsed],
        "warmMedianPrivateBytes": warm,
        "tailMedianPrivateBytes": tail,
        "growthBytes": tail - warm,
        "growthBudgetBytes": budget,
        "withinBudget": tail - warm <= budget,
    }


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--stage", type=Path, required=True)
    p.add_argument("--evidence", type=Path, required=True)
    p.add_argument("--minutes", type=int, default=30)
    a = p.parse_args()
    if not 1 <= a.minutes <= 120:
        raise ValueError("duration outside the supported range")
    evidence = a.evidence.resolve()
    evidence.mkdir(parents=True, exist_ok=False)
    steps = a.minutes * 60 * 60
    route = evidence / "input.json"
    subprocess.run(
        [
            sys.executable,
            Path(__file__).with_name("MakeStationExploration.py"),
            route,
            "--cycle-steps",
            str(steps),
        ],
        check=True,
    )
    user = C.WinDLL("user32", use_last_error=True)
    if hasattr(user, "SetThreadDpiAwarenessContext"):
        user.SetThreadDpiAwarenessContext(C.c_void_p(-4))
    start = time.monotonic()
    env = dict(
        os.environ,
        DOTNET_ROOT=str(evidence / "no-global-runtime"),
        DOTNET_ROOT_X64=str(evidence / "no-global-runtime"),
    )
    args = [
        a.stage.resolve() / "AntRuntime.exe",
        "--rhi=d3d12",
        "--render-hz=60",
        "--pace-render",
        "--resolution=1920x1080",
        "--timings=" + str(evidence / "timings.json"),
        "--replay=" + str(route),
        "--save=" + str(evidence / "player/save.json"),
    ]
    resized = []
    samples = []
    with (
        (evidence / "process.log").open("wb") as out,
        (evidence / "memory.jsonl").open("w", encoding="utf-8") as trace,
    ):
        proc = subprocess.Popen(
            list(map(str, args)), cwd=evidence, env=env, stdout=out, stderr=subprocess.STDOUT
        )
        original = None
        try:
            actions = [
                (0.20, "smaller"),
                (0.34, "restore"),
                (0.48, "focus"),
                (0.70, "smaller"),
                (0.82, "restore"),
            ]
            while proc.poll() is None:
                now = time.monotonic() - start
                if now > a.minutes * 60 + 240:
                    raise RuntimeError("shipping game did not finish its bounded input")
                sample = {"seconds": round(now, 3), **process_memory(proc._handle)}
                samples.append(sample)
                trace.write(json.dumps(sample) + "\n")
                trace.flush()
                hwnd = window_for(proc.pid)
                if hwnd and original is None:
                    rect = W.RECT()
                    if not user.GetWindowRect(W.HWND(hwnd), C.byref(rect)):
                        raise C.WinError(C.get_last_error())
                    original = (rect.right - rect.left, rect.bottom - rect.top)
                if hwnd and actions and now >= actions[0][0] * a.minutes * 60:
                    _, mode = actions.pop(0)
                    if mode == "focus":
                        assert user.PostMessageW(W.HWND(hwnd), 0x0008, 0, 0) and user.PostMessageW(
                            W.HWND(hwnd), 0x0007, 0, 0
                        )
                    else:
                        size = original if mode == "restore" else (1100, 760)
                        if not user.SetWindowPos(
                            W.HWND(hwnd), None, 0, 0, *size, 0x0002 | 0x0004 | 0x0010
                        ):
                            raise C.WinError(C.get_last_error())
                    resized.append({"seconds": round(now, 3), "action": mode})
                try:
                    proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    pass
            if proc.returncode:
                raise RuntimeError("shipping tour exited " + str(proc.returncode))
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=15)
    text = (evidence / "process.log").read_text(encoding="utf-8-sig", errors="replace")
    receipt = json.loads(
        next(
            row[len("AntRuntimeResult ") :]
            for row in reversed(text.splitlines())
            if row.startswith("AntRuntimeResult ")
        )
    )
    elapsed = time.monotonic() - start
    (evidence / "runtime.json").write_text(
        json.dumps(receipt, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    events = receipt["gameplay"]["events"]
    scenes = sum(e["name"] == "SceneActivated" for e in events)
    assert (
        receipt["success"]
        and receipt["gameplay"]["fixedSteps"] == steps
        and elapsed >= a.minutes * 60 - 0.25
    )
    assert receipt["gameplay"]["liveManagedComponents"] == 0 and scenes >= max(2, a.minutes * 2)
    assert sum(e["name"] == "LevelCompleted" for e in events) == 1
    assert sum(e["name"] == "EndingFullyServiced" for e in events) == 1
    assert len(resized) == 5 and (evidence / "timings.json").is_file()
    summary = {
        "realSeconds": round(elapsed, 3),
        "fixedSteps": steps,
        "presents": receipt["presented"],
        "sceneActivations": scenes,
        "managedComponentsAfterShutdown": receipt["gameplay"]["liveManagedComponents"],
        "windowOperations": resized,
        "memorySamples": len(samples),
        "privateMemoryTrend": memory_trend(samples),
        "peakWorkingBytes": max(s["peakWorkingBytes"] for s in samples),
        "finalPrivateBytes": samples[-1]["privateBytes"],
        "initialPrivateBytes": samples[0]["privateBytes"],
        "peakHandles": max(s["handles"] for s in samples),
        "managedRoot": receipt["gameplay"]["dotnetRoot"],
    }
    (evidence / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(summary))
    trend = summary["privateMemoryTrend"]
    if trend["available"] and not trend["withinBudget"]:
        raise RuntimeError("post-warmup native process memory did not stabilize")


if __name__ == "__main__":
    main()
