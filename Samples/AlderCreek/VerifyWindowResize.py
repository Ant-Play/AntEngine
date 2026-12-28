"""Validate native maximize and restore on the monitor used by a dedicated Alder Creek player."""

import argparse
import ctypes
from ctypes import wintypes
from pathlib import Path
import re
import sys
import time
import uuid

from PrepareArt import digest, write_json

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tests/Integration"))
from VerifyRepairStationWindow import RuntimeWindow, Windows


def wait_for(game, log, predicate, timeout=20):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if game.process.poll() is not None:
            raise RuntimeError(f"Player exited with {game.process.returncode}. See {log}")
        lines = log.read_text(encoding="utf-8", errors="replace") if log.is_file() else ""
        found = predicate(lines)
        if found:
            return found
        time.sleep(.08)
    raise RuntimeError(f"Timed out waiting for a presented frame in {log}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--cycles", type=int, default=2)
    parser.add_argument("--interactive", action="store_true", required=True,
                        help="Explicitly allow the test to open, maximize and restore a visible game window")
    args = parser.parse_args()
    if args.cycles < 1:
        parser.error("cycles must be positive")
    stage, work = args.stage.resolve(strict=True), args.work.resolve()
    if work.exists() and any(work.iterdir()):
        work = work / ("run-" + uuid.uuid4().hex[:12])
    work.mkdir(parents=True, exist_ok=True)
    log = work / "player.log"
    points = []
    game = None
    try:
        with RuntimeWindow(Windows(), stage, work, "maximize", "d3d12",
                           ["--resolution=1920x1080", "--log=" + str(log), "--save=" + str(work / "save.json")],
                           runtime_defaults=("--present-hz=60",)) as game:
            game.wait_until_visible()
            game.windows.api.IsIconic.argtypes = [wintypes.HWND]
            game.windows.api.IsIconic.restype = wintypes.BOOL
            wait_for(game, log, lambda text: "Presented=1 " in text)
            original = game.client_size()
            for cycle in range(args.cycles):
                for label, command in (("maximize", 0xF030), ("restore", 0xF120)):
                    if label == "restore" and game.windows.api.IsIconic(game.window):
                        game.post("restore from minimized state", 0x0112, 0xF120)
                        wait_for(game, log, lambda _: not game.windows.api.IsIconic(game.window))
                    start = len(log.read_text(encoding="utf-8", errors="replace"))
                    game.post(label, 0x0112, command)
                    def requested_size(text):
                        for match in re.finditer(r"Window size=(\d+)x(\d+) presented=(\d+)", text[start:]):
                            size = tuple(map(int, match.groups()[:2]))
                            if min(size) > 0 and (size == tuple(original)) == (label == "restore"):
                                return match
                        return None
                    size_event = wait_for(game, log, requested_size)
                    width, height, initial = map(int, size_event.groups())
                    current = [width, height]
                    def advanced(text):
                        events = text[start:]
                        sizes = re.findall(r"Window size=(\d+)x(\d+) presented=(\d+)", events)
                        if not sizes or list(map(int, sizes[-1][:2])) != current:
                            return None
                        reports = re.findall(r"Presented=(\d+) fixedStep", events)
                        return int(reports[-1]) if reports and int(reports[-1]) >= int(sizes[-1][2]) + 32 else None
                    last = wait_for(game, log, advanced)
                    points.append({"cycle": cycle+1, "action": label, "client": current, "resizedAt": initial, "confirmedPresent": last})
            exit_code = game.close()
            if exit_code != 0:
                raise RuntimeError(f"Player closed with {exit_code}")
    finally:
        write_json(work / "resize.json", {"exe": digest(stage / "AntRuntime.exe"), "manifest": digest(stage / "Manifest.json"),
                   "exitCode": game.process.poll() if game is not None else None, "observations": points})
    print(work / "resize.json", points, flush=True)


if __name__ == "__main__":
    main()
