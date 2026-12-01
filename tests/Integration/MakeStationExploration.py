"""Generate an input-only full service route through the two authored rooms."""

from __future__ import annotations
import argparse
import json
import math
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Samples/RepairStation/Tools"))
from AssembleStation import compose


class Walk:
    def __init__(self):
        self.frames = []
        self.stops = {}
        self.reset()

    def reset(self):
        self.x = self.y = self.yaw = self.pitch = 0.0

    def look(self, yaw, pitch=0):
        dx = round(math.remainder(yaw - self.yaw, 360) / 0.12)
        dy = round((self.pitch - pitch) / 0.12)
        self.frames.append([0, 0, dx, dy, False])
        self.yaw = math.remainder(self.yaw + dx * 0.12, 360)
        self.pitch = max(-85, min(85, self.pitch - dy * 0.12))

    def go(self, x, y):
        dx, dy = x - self.x, y - self.y
        length = math.hypot(dx, dy)
        if length < 0.02:
            return
        self.look(math.degrees(math.atan2(dy, dx)))
        steps = round(length / (2.8 / 60.0))
        self.frames.extend([[1, 0, 0, 0, False]] * steps)
        delta = steps * 2.8 / 60.0
        self.x += math.cos(math.radians(self.yaw)) * delta
        self.y += math.sin(math.radians(self.yaw)) * delta

    def interact(self):
        self.frames.extend([[0, 0, 0, 0, True], [0, 0, 0, 0, False]])

    def panel(self, layout, name):
        p = layout["servicePanels"][name]
        x, y, _ = p["standAt"]
        self.go(x, 0)
        self.go(x, y)
        ax, ay, az = p["aimAt"]
        dy, dx = ay - self.y, ax - self.x
        self.look(
            math.degrees(math.atan2(dy, dx)),
            math.degrees(math.atan2(az - 1.58, math.hypot(dx, dy))),
        )
        self.interact()
        self.stops[name] = len(self.frames)
        self.go(x, 0)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--stop-at", default="")
    parser.add_argument(
        "--cycle-steps",
        type=int,
        default=0,
        help="repeat the two-area route using the public return terminal",
    )
    args = parser.parse_args()
    arrival, turbine = [s.layout() for s in compose({})]
    walk = Walk()
    walk.stops["arrival"] = 1
    walk.go(4.65, 0)
    walk.look(0)
    walk.interact()
    walk.panel(arrival, "panel-grid")
    walk.go(11.5, 0)
    walk.look(0)
    walk.interact()
    walk.panel(arrival, "panel-thermal")
    walk.go(26.24, 0)
    walk.reset()
    walk.go(5.6, 0)
    walk.look(0)
    walk.interact()
    walk.panel(turbine, "panel-regulator")
    walk.go(16.5, 0)
    walk.look(0)
    walk.interact()
    walk.go(25.3, 0)
    walk.look(51, 2)
    walk.stops["turbine"] = len(walk.frames)
    walk.panel(turbine, "panel-return")
    walk.panel(turbine, "panel-log")
    walk.go(36.0, 0)
    if args.cycle_steps:
        if args.stop_at or args.cycle_steps < 1:
            parser.error("invalid loop duration")
        walk.go(35.2, 0)
        walk.go(35.2, -1.76)
        walk.look(-90, -10)
        walk.interact()
        walk.frames.extend([[0, 0, 0, 0, False]] * 4)
        period = len(walk.frames)
        walk.frames = (walk.frames * ((args.cycle_steps + period - 1) // period))[
            : args.cycle_steps
        ]
    else:
        walk.frames.extend([[0, 0, 0, 0, False]] * 12)
    if args.stop_at:
        if args.stop_at not in walk.stops:
            parser.error("unknown route stop")
        walk.frames = walk.frames[: walk.stops[args.stop_at]] + [[0, 0, 0, 0, False]] * 6
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps({"version": 1, "simulationHz": 60, "frames": walk.frames}, separators=(",", ":"))
        + "\n",
        encoding="utf-8",
    )
    print(f"{len(walk.frames)} sampled input steps; checkpoints {walk.stops}")


if __name__ == "__main__":
    main()
