"""Photograph both crossings at fixed eye height and at curb level."""
import argparse
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from SourceArt.Promenade import Capture

CROSSINGS = json.loads((HERE / "Crossings.json").read_bytes())


def shoot(stage, work, preset):
    Capture.cameras.update(CROSSINGS)
    Capture.shots(stage, work, list(CROSSINGS), preset)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--preset", choices=["afternoon", "blue-hour"], default="afternoon")
    args = parser.parse_args()
    shoot(args.stage.resolve(strict=True), args.work.resolve(), args.preset)
