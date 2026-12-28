"""Exercise the installed game through PID-bound Win32 messages, without replay or global input."""

import argparse
import ctypes
from ctypes import wintypes
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import time
import uuid


WM_CLOSE = 0x0010
WM_SETFOCUS = 0x0007
WM_KILLFOCUS = 0x0008
WM_KEYDOWN = 0x0100
WM_KEYUP = 0x0101
WM_LBUTTONDOWN = 0x0201
WM_LBUTTONUP = 0x0202


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def emit_json(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


class Windows:
    def __init__(self):
        self.api = ctypes.WinDLL("user32", use_last_error=True)
        self.api.SetThreadDpiAwarenessContext.argtypes = (wintypes.HANDLE,)
        self.api.SetThreadDpiAwarenessContext.restype = wintypes.HANDLE
        if not self.api.SetThreadDpiAwarenessContext(wintypes.HANDLE(-4)):
            raise ctypes.WinError(ctypes.get_last_error())
        self.callback = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        self.api.EnumWindows.argtypes = (self.callback, wintypes.LPARAM)
        self.api.EnumWindows.restype = wintypes.BOOL
        self.api.GetWindowThreadProcessId.argtypes = (wintypes.HWND, ctypes.POINTER(wintypes.DWORD))
        self.api.GetWindowThreadProcessId.restype = wintypes.DWORD
        self.api.GetClassNameW.argtypes = (wintypes.HWND, wintypes.LPWSTR, ctypes.c_int)
        self.api.GetClassNameW.restype = ctypes.c_int
        self.api.IsWindowVisible.argtypes = (wintypes.HWND,)
        self.api.IsWindowVisible.restype = wintypes.BOOL
        self.api.GetClientRect.argtypes = (wintypes.HWND, ctypes.POINTER(wintypes.RECT))
        self.api.GetClientRect.restype = wintypes.BOOL
        self.api.GetWindowRect.argtypes = (wintypes.HWND, ctypes.POINTER(wintypes.RECT))
        self.api.GetWindowRect.restype = wintypes.BOOL
        self.api.PostMessageW.argtypes = (
            wintypes.HWND,
            wintypes.UINT,
            wintypes.WPARAM,
            wintypes.LPARAM,
        )
        self.api.PostMessageW.restype = wintypes.BOOL
        self.api.SendMessageTimeoutW.argtypes = (
            wintypes.HWND,
            wintypes.UINT,
            wintypes.WPARAM,
            wintypes.LPARAM,
            wintypes.UINT,
            wintypes.UINT,
            ctypes.POINTER(ctypes.c_size_t),
        )
        self.api.SendMessageTimeoutW.restype = wintypes.LPARAM
        self.api.SetWindowPos.argtypes = (
            wintypes.HWND,
            wintypes.HWND,
            ctypes.c_int,
            ctypes.c_int,
            ctypes.c_int,
            ctypes.c_int,
            wintypes.UINT,
        )
        self.api.SetWindowPos.restype = wintypes.BOOL

    def pid(self, window):
        process = wintypes.DWORD()
        self.api.GetWindowThreadProcessId(window, ctypes.byref(process))
        return process.value

    def find_game_window(self, pid, *, include_hidden=False):
        windows = []

        @self.callback
        def visit(window, unused):
            if self.pid(window) == pid:
                name = ctypes.create_unicode_buffer(128)
                self.api.GetClassNameW(window, name, len(name))
                if name.value == "AntEngineWindow" and (include_hidden or self.api.IsWindowVisible(window)):
                    windows.append(window)
            return True

        self.api.EnumWindows(visit, 0)
        require(len(windows) <= 1, "the game PID owns more than one visible engine window")
        return windows[0] if windows else None

    def is_pumping_messages(self, window):
        result = ctypes.c_size_t()
        # WM_NULL is a non-mutating readiness probe. Redirected C++ stdout may stay buffered.
        return bool(
            self.api.SendMessageTimeoutW(window, 0, 0, 0, 0x0003, 100, ctypes.byref(result))
        )


class RuntimeWindow:
    def __init__(self, windows, stage, evidence, label, backend, extra, *,
                 runtime_defaults=("--render-hz=60", "--pace-render", "--frame-report")):
        self.windows = windows
        self.evidence = evidence
        self.label = label
        self.log = evidence / f"{label}.stdout.log"
        self.errors = evidence / f"{label}.stderr.log"
        self.input_log = []
        self.window = None
        self.started = time.monotonic()
        self.arguments = [
            str(stage / "AntRuntime.exe"),
            f"--rhi={backend}",
            *runtime_defaults,
            *extra,
        ]
        startup = subprocess.STARTUPINFO(dwFlags=subprocess.STARTF_USESHOWWINDOW, wShowWindow=4)
        env = {**os.environ, "TEMP": str(evidence), "TMP": str(evidence)}
        with self.log.open("wb") as stdout, self.errors.open("wb") as stderr:
            self.process = subprocess.Popen(
                self.arguments,
                cwd=evidence,
                env=env,
                startupinfo=startup,
                stdin=subprocess.DEVNULL,
                stdout=stdout,
                stderr=stderr,
            )

    def __enter__(self):
        return self

    def __exit__(self, kind, value, trace):
        cleanup = "normal WM_CLOSE"
        if self.process.poll() is None:
            try:
                self.close()
            except (OSError, RuntimeError, subprocess.TimeoutExpired):
                cleanup = "terminated owned process after failed or timed out close"
                self.process.kill()
                self.process.wait(timeout=5)
        emit_json(
            self.evidence / f"{self.label}.input.json",
            {
                "pid": self.process.pid,
                "hwnd": self.window,
                "arguments": self.arguments,
                "method": "targeted Win32 PostMessageW and SetWindowPos; no replay or global input",
                "events": self.input_log,
                "exit": self.process.returncode,
                "cleanup": cleanup,
            },
        )

    def wait_until_visible(self, settle_seconds=0.75):
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            require(self.process.poll() is None, "runtime exited before its window became ready")
            self.window = self.windows.find_game_window(self.process.pid)
            if self.window and self.windows.is_pumping_messages(self.window):
                if settle_seconds:
                    time.sleep(settle_seconds)
                self.check_ownership()
                self.record("visible game window pumps messages", size=self.client_size())
                return
            time.sleep(0.03)
        raise RuntimeError("timed out waiting for a responsive visible game window")

    def check_ownership(self):
        require(
            self.window
            and self.process.poll() is None
            and self.windows.pid(self.window) == self.process.pid,
            "the window no longer belongs to the launched game process",
        )

    def record(self, action, **fields):
        self.input_log.append(
            {
                "elapsedMs": round((time.monotonic() - self.started) * 1000, 3),
                "action": action,
                **fields,
            }
        )

    def post(self, action, message, wparam=0, lparam=0):
        self.check_ownership()
        if not self.windows.api.PostMessageW(self.window, message, wparam, lparam):
            raise ctypes.WinError(ctypes.get_last_error())
        self.record(action, message=message, wparam=wparam, lparam=lparam)

    def key(self, label, virtual_key, pressed):
        self.post(
            label, WM_KEYDOWN if pressed else WM_KEYUP, virtual_key, 1 if pressed else -0x3FFFFFFF
        )

    def press(self, label, virtual_key):
        self.key(label + " down", virtual_key, True)
        self.key(label + " up", virtual_key, False)

    def client_size(self):
        self.check_ownership()
        rect = wintypes.RECT()
        if not self.windows.api.GetClientRect(self.window, ctypes.byref(rect)):
            raise ctypes.WinError(ctypes.get_last_error())
        return (rect.right - rect.left, rect.bottom - rect.top)

    def resize(self):
        initial = self.client_size()
        outer = wintypes.RECT()
        if not self.windows.api.GetWindowRect(self.window, ctypes.byref(outer)):
            raise ctypes.WinError(ctypes.get_last_error())
        width = max(outer.right - outer.left - 240, 720)
        height = max(outer.bottom - outer.top - 120, 460)
        # No move, activation, or Z-order change. User32 generates WM_SIZE for this window.
        if not self.windows.api.SetWindowPos(self.window, None, 0, 0, width, height, 0x0016):
            raise ctypes.WinError(ctypes.get_last_error())
        final = self.client_size()
        self.record("resize by SetWindowPos", before=initial, after=final)
        require(
            final != initial and final[0] > 0 and final[1] > 0, "visible game client did not resize"
        )
        return final

    def close(self):
        if self.process.poll() is None and self.window:
            self.post("close game window", WM_CLOSE)
        return self.process.wait(timeout=12)

    def result(self):
        prefix = "AntRuntimeResult "
        combined = (
            self.log.read_text(encoding="utf-8") + "\n" + self.errors.read_text(encoding="utf-8")
        )
        receipts = [
            json.loads(line[len(prefix) :])
            for line in combined.splitlines()
            if line.startswith(prefix)
        ]
        require(len(receipts) == 1, f"{self.label} did not emit exactly one runtime receipt")
        receipt = receipts[0]
        emit_json(self.evidence / f"{self.label}.json", receipt)
        require(
            self.process.returncode == 0 and receipt["success"],
            f"{self.label} failed: {receipt.get('error')}",
        )
        require(
            not receipt["validatedOnly"] and receipt["presented"] > 0,
            "runtime did not present game frames",
        )
        return receipt


def events(report, name):
    return [event for event in report["gameplay"]["events"] if event["name"] == name]


def exercise(stage, evidence, backend, route_seconds):
    windows = Windows()
    save = evidence / "save.json"
    recording = evidence / "live-actions.json"
    hud = evidence / "hud.bmp"
    with RuntimeWindow(
        windows,
        stage,
        evidence,
        "first",
        backend,
        [f"--save={save}", f"--record={recording}", f"--hud-capture={hud}"],
    ) as game:
        game.wait_until_visible()
        game.post("focus input for test, no activation", WM_SETFOCUS)
        dimensions = game.resize()
        game.key("W forward", ord("W"), True)
        time.sleep(0.36)
        game.post("signal focus loss while holding W, no key-up", WM_KILLFOCUS)
        time.sleep(0.52)
        game.post("signal focus return with no new movement input", WM_SETFOCUS)
        time.sleep(0.22)

        click_at = (dimensions[1] // 2 << 16) | (dimensions[0] // 2)
        game.post("mouse button interact down", WM_LBUTTONDOWN, 1, click_at)
        game.post("mouse button interact up", WM_LBUTTONUP, 0, click_at)
        time.sleep(0.18)
        game.press("Esc pause", 0x1B)
        time.sleep(0.15)
        game.press("volume down while paused", 0x6D)
        game.press("volume restore while paused", 0x6B)
        time.sleep(0.2)
        game.press("Esc resume", 0x1B)
        time.sleep(0.18)

        deadline = time.monotonic() + route_seconds
        while time.monotonic() < deadline:
            # The independent focus-loss phase above uses an uninterrupted W hold. During
            # traversal use distinct presses so another local application's activation
            # cannot clear the only movement edge for the entire remainder of the tour.
            game.key("W route", ord("W"), True)
            game.press("E interact", ord("E"))
            time.sleep(0.2)
            game.key("W route", ord("W"), False)
            try:
                if read_json(save)["state"].get("completed", False):
                    break
            except (OSError, json.JSONDecodeError):
                continue
        time.sleep(0.25)
        game.close()
        report = game.result()

    frames = read_json(recording)["frames"]
    first_forward = next(index for index, frame in enumerate(frames) if frame[0] == 1)
    focused_movement_end = next(
        index for index in range(first_forward, len(frames)) if frames[index][0] == 0
    )
    mouse_frame = next(index for index, frame in enumerate(frames) if frame[4])
    require(
        focused_movement_end - first_forward >= 7,
        "W didn't move the gameplay input before focus loss",
    )
    require(
        mouse_frame - focused_movement_end >= 20
        and all(frame[0] == 0 for frame in frames[focused_movement_end:mouse_frame]),
        "forward stayed active after the focus-loss event or on focus return",
    )
    partitions = events(report, "PauseChanged")
    require(
        [row["value"] for row in partitions] == ["paused", "running"]
        and partitions[0]["step"] == partitions[1]["step"],
        "simulation advanced while paused or did not resume",
    )
    require(
        mouse_frame + 1 < partitions[0]["step"],
        "the mouse-button interaction did not reach the simulation before the E route",
    )
    require(
        len(events(report, "VolumeChanged")) == 2, "pause settings did not receive both volume keys"
    )
    require(
        len(events(report, "PartCollected")) >= 1
        and events(report, "PartCollected")[0]["step"] > partitions[1]["step"],
        "the E-key route did not collect a part after the separate mouse interaction",
    )
    require(report["gameplay"]["replayFinished"] is False, "the runtime reported replay completion")

    bmp = hud.read_bytes()
    pixel_offset = struct.unpack_from("<I", bmp, 10)[0]
    width, height = struct.unpack_from("<ii", bmp, 18)
    require(
        bmp.startswith(b"BM")
        and (width, abs(height)) == dimensions
        and any(bmp[pixel_offset + 3 :: 4]),
        "HUD readback did not match the resized native client area",
    )
    saved = read_json(save)
    with RuntimeWindow(
        windows, stage, evidence, "resumed", backend, [f"--save={save}", "--resume"]
    ) as game:
        game.wait_until_visible()
        time.sleep(0.35)
        game.close()
        resumed = game.result()

    require(
        resumed["gameplay"]["restored"] and len(events(resumed, "CheckpointRestored")) == 1,
        "the reopened game did not restore the saved checkpoint",
    )
    require(
        resumed["activeScene"] == saved["scene"] and not events(resumed, "PartCollected"),
        "reopening did not preserve the scene or it replayed the pickup",
    )
    require(
        math.dist(resumed["gameplay"]["position"], saved["position"]) <= 0.03,
        "reopened player position differs from the checkpoint",
    )
    return {
        "method": "PID-bound Win32 messages and actual Win32 resize; no physical input or replay",
        "stage": str(stage),
        "manifestSha256": hashlib.sha256((stage / "Manifest.json").read_bytes()).hexdigest(),
        "executableSha256": hashlib.sha256((stage / "AntRuntime.exe").read_bytes()).hexdigest(),
        "backend": backend,
        "clientSize": dimensions,
        "frames": report["presented"],
        "firstForwardStep": first_forward + 1,
        "idleStepsAfterFocusLoss": mouse_frame - focused_movement_end,
        "mouseInteractionStep": mouse_frame + 1,
        "pauseResume": partitions,
        "partCount": len(events(report, "PartCollected")),
        "doorCount": len(events(report, "DoorOpened")),
        "sceneCount": len(events(report, "SceneActivated")),
        "completionCount": len(events(report, "LevelCompleted")),
        "checkpointCount": len(events(report, "CheckpointSaved")),
        "resumedScene": resumed["activeScene"],
        "resumedPosition": resumed["gameplay"]["position"],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--rhi", choices=("null", "d3d12"), default="null")
    parser.add_argument("--route-seconds", type=float, default=30.0)
    parser.add_argument("--require-two-zones", action="store_true")
    args = parser.parse_args()
    if os.name != "nt":
        parser.error("the runtime window fixture requires Windows")
    stage = args.stage.resolve(strict=True)
    root = args.evidence.resolve()
    require(not root.is_relative_to(stage), "give the fixture an evidence path outside the stage")
    require(
        args.route_seconds > 0 and math.isfinite(args.route_seconds),
        "route-seconds must be positive",
    )
    evidence = root / ("window-" + uuid.uuid4().hex[:12])
    evidence.mkdir(parents=True)
    print(f"Evidence: {evidence}", flush=True)
    try:
        summary = exercise(stage, evidence, args.rhi, args.route_seconds)
        if args.require_two_zones:
            require(
                summary["sceneCount"] == 2
                and summary["partCount"] == 2
                and summary["doorCount"] == 2
                and summary["completionCount"] == 1,
                "the live route did not complete both areas",
            )
        emit_json(evidence / "summary.json", {"ok": True, **summary})
        print(json.dumps(summary, ensure_ascii=False))
        return 0
    except (OSError, RuntimeError, subprocess.TimeoutExpired, ValueError, StopIteration) as error:
        emit_json(
            evidence / "failure.json", {"ok": False, "error": str(error) or type(error).__name__}
        )
        print(f"Failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
