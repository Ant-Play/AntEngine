"""Measure live Alder Creek startup, W feedback, resize/restore, and D3D12 pixels."""

import argparse
import ctypes
from ctypes import wintypes
import hashlib
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import time
import uuid

from VerifyRepairStationWindow import (
    RuntimeWindow, Windows, WM_SETFOCUS, emit_json, read_json, require,
)


class Qpc:
    def __init__(self):
        api = ctypes.WinDLL("kernel32", use_last_error=True)
        self.query = api.QueryPerformanceCounter
        self.query.argtypes = (ctypes.POINTER(ctypes.c_longlong),)
        self.query.restype = wintypes.BOOL
        frequency = ctypes.c_longlong()
        if not api.QueryPerformanceFrequency(ctypes.byref(frequency)):
            raise ctypes.WinError(ctypes.get_last_error())
        self.frequency = frequency.value

    def ticks(self):
        result = ctypes.c_longlong()
        if not self.query(ctypes.byref(result)):
            raise ctypes.WinError(ctypes.get_last_error())
        return result.value


class AlderWindow(RuntimeWindow):
    def __init__(self, windows, qpc, stage, evidence, label, extra):
        self.qpc = qpc
        self.launch_ticks = qpc.ticks()
        super().__init__(windows, stage, evidence, label, "d3d12", extra, runtime_defaults=())

    def record(self, action, **fields):
        super().record(action, qpcTicks=self.qpc.ticks(), **fields)

    def outer_size(self):
        self.check_ownership()
        rect = wintypes.RECT()
        if not self.windows.api.GetWindowRect(self.window, ctypes.byref(rect)):
            raise ctypes.WinError(ctypes.get_last_error())
        return rect.right - rect.left, rect.bottom - rect.top

    def resize_to(self, action, outer):
        before = self.client_size()
        if not self.windows.api.SetWindowPos(self.window, None, 0, 0, *outer, 0x0016):
            raise ctypes.WinError(ctypes.get_last_error())
        after = self.client_size()
        require(min(after) > 0 and before != after, "owned game window did not resize")
        self.record(action, before=before, after=after)
        return after

    def hold_forward(self, label, seconds):
        self.key(label + " W down", ord("W"), True)
        time.sleep(seconds)
        self.key(label + " W up", ord("W"), False)

    def movement_feedback(self, key):
        prefix = "AntLiveControl "
        samples = []
        for line in self.log.read_text(encoding="utf-8", errors="replace").splitlines():
            if line.startswith(prefix):
                try:
                    sample = json.loads(line[len(prefix):])
                except json.JSONDecodeError:
                    continue  # A line may still be getting flushed.
                if sample["kind"] == "movement" and sample["keyCode"] == ord(key):
                    samples.append(sample)
        return samples

    def move_until_presented(self, label, key="W"):
        baseline = len(self.movement_feedback(key))
        self.key(f"{label} {key} down", ord(key), True)
        try:
            deadline = time.monotonic() + 8
            while time.monotonic() < deadline:
                self.check_ownership()
                samples = self.movement_feedback(key)
                if len(samples) > baseline:
                    self.record(f"{label} {key} reached a presented frame", presentFrame=samples[-1]["presentFrame"])
                    return
                time.sleep(0.025)
            raise RuntimeError(f"{label} {key} did not change the player's presented position")
        finally:
            if self.process.poll() is None:
                self.key(f"{label} {key} up", ord(key), False)


def verify_control(sample):
    require(sample["presentFrame"] > 0 and sample["stepAtPresent"] > sample["stepAtDispatch"],
            "live input did not drive a newer presented simulation step")
    require(sample["dispatchWallMs"] <= sample["presentWallMs"] and sample["inputToPresentMs"] >= 0,
            "live input clock ordering is invalid")
    if sample["kind"] == "movement":
        before, after = sample["feetAtDispatch"], sample["feetAtPresent"]
        require(math.dist(before[:2], after[:2]) > 0.00001, "movement feedback lacks horizontal foot displacement")
    else:
        require((sample["yawAtDispatch"], sample["pitchAtDispatch"]) !=
                (sample["yawAtPresent"], sample["pitchAtPresent"]), "look feedback lacks a camera change")


def time_window(windows, qpc, stage, evidence, steady, mode, resolution, latency, input_pairs):
    timings = evidence / "live.timings.json"
    recording = evidence / "live.actions.json"
    save = evidence / "live.save.json"
    paced = mode in ("paced", "realtime-paced")
    if mode == "realtime-paced":
        pacing_flags = ["--present-hz=60"]
    else:
        pacing_flags = ["--render-hz=60", "--pace-render"] if paced else []
    if latency is not None:
        pacing_flags.append("--vsync-frame-latency=" + latency)
    with AlderWindow(windows, qpc, stage, evidence, "live", [
        "--resolution=" + resolution, *pacing_flags, f"--timings={timings}", f"--record={recording}", f"--save={save}",
    ]) as game:
        game.wait_until_visible(settle_seconds=0)
        game.post("focus owned window input", WM_SETFOCUS)
        game.move_until_presented("initial")
        time.sleep(0.25)
        original_client, original_outer = game.client_size(), game.outer_size()
        reduced = game.resize_to("reduce owned window size", (original_outer[0] - 240, original_outer[1] - 120))
        time.sleep(0.8)
        restored = game.resize_to("restore owned window size", original_outer)
        require(restored == original_client, "restored client size differs from its original dimensions")
        time.sleep(0.45)
        game.post("restore owned window input focus", WM_SETFOCUS)
        game.move_until_presented("after restore")
        # Sample after resize and cold region publication have settled. Paired inputs keep the
        # player near the same point for repeated comparisons of the presentation policy.
        time.sleep(steady)
        for index in range(input_pairs):
            for key in ("W", "S"):
                time.sleep(0.12)
                game.move_until_presented(f"steady {index + 1}", key)
        game.close()
        runtime = game.result()
        launch_ticks = game.launch_ticks

    trace = read_json(timings)
    runtime_mode = trace["mode"]
    require(trace["success"] and not any(runtime_mode[key] for key in ("replay", "frameReadback", "frameReport")),
            "the timing process enabled replay, GPU readback, or per-frame JSON diagnostics")
    require((runtime_mode["vsync"], runtime_mode["paced"], runtime_mode["syntheticDeltaHz"]) == (not paced, paced, 60 if mode == "paced" else 0),
            f"runtime did not use the requested {mode} timing mode")
    if mode == "realtime-paced":
        require(runtime_mode["presentHz"] == 60, "real-time window did not request the 60 Hz presentation clock")
    if latency is not None:
        expected = 0 if latency == "legacy" else int(latency)
        require(runtime_mode["vsyncFrameLatencyConfigured"] == expected,
                f"requested DXGI maximum frame latency {latency}, actual configuration was {runtime_mode['vsyncFrameLatencyConfigured']}")
        if expected:
            wait = trace["windowFrameWait"]
            require(wait["ready"] > 0 and wait["failed"] == 0, "the waitable swap chain did not supply frame opportunities")
    pacing = trace["framePacing"]
    if paced:
        require(pacing["renderedFrames"] == runtime["presented"] and pacing["renderedFrames"] > 0,
                "pacing trace did not account for every presented frame")
    else:
        require(pacing is None, "ordinary VSync game unexpectedly enabled explicit pacing")
    activity = trace["livePlayerControl"]
    first = activity["first"]
    require(first is not None, "no actual gameplay input was observed in a presented frame")
    verify_control(first)
    walking = [sample for sample in activity["samples"] if sample["kind"] == "movement" and sample["keyCode"] == ord("W")]
    require(len(walking) >= 2, "initial and restored W presses did not each produce presented foot movement")
    movements = [sample for sample in activity["samples"] if sample["kind"] == "movement"]
    steady_movements = [sample for sample in movements if sample["presentFrame"] > walking[1]["presentFrame"]]
    require(len(steady_movements) == input_pairs * 2 and
            [sample["keyCode"] for sample in steady_movements] == [ord("W"), ord("S")] * input_pairs,
            "the requested steady W/S input sequence was not presented")
    for sample in movements:
        verify_control(sample)
    actions = read_json(recording)["frames"]
    runs = sum(action[0] == 1 and (index == 0 or actions[index - 1][0] != 1)
               for index, action in enumerate(actions))
    require(runs >= 2, "recorded gameplay actions lack separate W presses")

    changes = trace["resize"]["changes"]
    narrowed = next(change for change in changes if (change["width"], change["height"]) == reduced
                    and change["presentFrame"] is not None)
    restore = next(change for change in changes if (change["width"], change["height"]) == restored
                   and change["presentFrame"] is not None and change["presentFrame"] > narrowed["presentFrame"])
    require(walking[0]["presentFrame"] < narrowed["presentFrame"] < restore["presentFrame"] < walking[1]["presentFrame"],
            "presented resize and restoration did not separate the two successful W inputs")
    require(trace["resize"]["applied"] >= 2, "renderer did not report both resize applications")

    clock = activity["clock"]
    require(clock and clock["qpcFrequency"] == qpc.frequency, "runtime and launcher QPC frequencies differ")
    runtime_from_launch = (clock["qpcTicks"] - launch_ticks) * 1000.0 / qpc.frequency - clock["traceWallMs"]
    corrected_dispatch = runtime_from_launch + first["dispatchWallMs"]
    corrected_first = runtime_from_launch + first["presentWallMs"]
    require(0 <= corrected_dispatch <= corrected_first, "launch and runtime clocks did not align")
    percentiles = activity["frameTiming"]
    for label, result in percentiles.items():
        require(result["samples"] and 0 <= result["p95Ms"] <= result["p99Ms"] <= result["maxMs"],
                f"no valid p95/p99 for {label}, increase the steady sample duration")
    return {
        "launchToFirstPresentMs": runtime_from_launch + trace["firstPresentedWallMs"],
        "launchToFirstInputDispatchMs": corrected_dispatch,
        "launchToFirstControllablePresentMs": corrected_first,
        "inputDispatchToPresentMs": first["inputToPresentMs"],
        "firstControl": first,
        "movementAfterRestore": walking[1],
        "steadyInputToPresentMs": [sample["inputToPresentMs"] for sample in steady_movements],
        "renderTiming": percentiles,
        "mode": runtime_mode,
        "framePacing": pacing,
        "windowFrameWait": trace.get("windowFrameWait"),
        "framesPresented": runtime["presented"],
        "windowChanges": {"reduced": narrowed, "restored": restore, "applied": trace["resize"]["applied"]},
        "firstControlClock": "launcher and runtime QPC, rendered feedback at successful Present return",
        "trace": timings.name,
        "actions": recording.name,
    }


def inspect_ppm(path):
    data = path.read_bytes()
    header, dimensions, maximum, pixels = data.split(b"\n", 3)
    require(header == b"P6" and maximum == b"255", "expected a D3D12 RGB frame capture")
    width, height = map(int, dimensions.split())
    require(width > 0 and height > 0 and len(pixels) == width * height * 3, "frame capture byte count is invalid")
    sample = bytes(pixels[index] for index in range(0, len(pixels), 37))
    require(max(sample) - min(sample) >= 16 and len(set(sample)) >= 24, "frame pixels appear blank or uniform")
    return {"file": path.name, "width": width, "height": height, "sha256": hashlib.sha256(data).hexdigest()}, sample


def collect_pixels(windows, qpc, stage, evidence, resolution):
    image = evidence / "frame.ppm"
    recording = evidence / "pixels.actions.json"
    with AlderWindow(windows, qpc, stage, evidence, "pixels", [
        "--resolution=" + resolution, "--frames=90", "--capture-frames=1", f"--frame-capture={image}",
        "--render-hz=60", "--pace-render",
        f"--record={recording}", f"--save={evidence / 'pixels.save.json'}",
    ]) as game:
        game.wait_until_visible(settle_seconds=0)
        game.post("focus owned window for pixel evidence", WM_SETFOCUS)
        game.hold_forward("pixel evidence", 0.55)
        game.process.wait(timeout=45)
        runtime = game.result()
    require(runtime["presented"] == 90 and any(frame[0] == 1 for frame in read_json(recording)["frames"]),
            "pixel evidence process did not present the planned frames with recorded live movement")
    first, start = inspect_ppm(evidence / "frame-1.ppm")
    last, finish = inspect_ppm(image)
    require((first["width"], first["height"]) == (last["width"], last["height"]), "pixel evidence dimensions differ")
    changed = sum(a != b for a, b in zip(start, finish, strict=True)) / len(start)
    require(changed >= 0.01, "initial and later rendered pixels lack visible variation")
    return {"method": "separate live-input run with owner-process D3D12 backbuffer readback",
            "first": first, "last": last, "changedSampleFraction": changed, "framesPresented": runtime["presented"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True, help="Existing AntCook stage with AntRuntime.exe")
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--steady-seconds", type=float, default=8)
    parser.add_argument("--steady-input-pairs", type=int, default=0, choices=range(0, 33), metavar="0..32",
                        help="After settling, measure forward/backward input-to-present times on the same street")
    parser.add_argument("--resolution", default="1280x720", choices=("1280x720", "1920x1080"))
    parser.add_argument("--vsync-frame-latency", choices=("legacy", "1", "2"),
                        help="Exercise the requested DXGI maximum latency in live mode")
    parser.add_argument("--mode", choices=("live", "paced", "realtime-paced"), default="live",
                        help="live uses VSync; realtime-paced requests a 60 Hz presentation cadence with real delta; paced also fixes the simulation delta")
    args = parser.parse_args()
    if os.name != "nt":
        parser.error("the Alder Creek window fixture requires Windows")
    if args.vsync_frame_latency is not None and args.mode != "live":
        parser.error("vsync-frame-latency requires live mode")
    stage, evidence_root = args.stage.resolve(strict=True), args.evidence.resolve()
    require(evidence_root.drive.casefold() == stage.drive.casefold() and not evidence_root.is_relative_to(stage),
            "choose an evidence directory on the project drive outside the staged package")
    require(0 < args.steady_seconds <= 120 and math.isfinite(args.steady_seconds), "steady-seconds must be in (0,120]")
    evidence = evidence_root / ("alder-creek-window-" + uuid.uuid4().hex[:12])
    evidence.mkdir(parents=True)
    print(f"Evidence: {evidence}", flush=True)
    try:
        windows, qpc = Windows(), Qpc()
        live = time_window(windows, qpc, stage, evidence, args.steady_seconds, args.mode, args.resolution,
                           args.vsync_frame_latency, args.steady_input_pairs)
        pixels = collect_pixels(windows, qpc, stage, evidence, args.resolution)
        summary = {
            "ok": True, "stage": str(stage),
            "manifestSha256": hashlib.sha256((stage / "Manifest.json").read_bytes()).hexdigest(),
            "executableSha256": hashlib.sha256((stage / "AntRuntime.exe").read_bytes()).hexdigest(),
            "timingMode": args.mode,
            "liveTiming": live, "pixels": pixels,
        }
        emit_json(evidence / "summary.json", summary)
        print(json.dumps(summary, ensure_ascii=False))
        return 0
    except (OSError, RuntimeError, subprocess.TimeoutExpired, ValueError, StopIteration) as error:
        emit_json(evidence / "failure.json", {"ok": False, "error": str(error) or type(error).__name__})
        print(f"Failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
