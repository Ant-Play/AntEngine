"""Audit a fixed-camera VerifyCoachwork trace over every phase of the temporal jitter pattern."""

import argparse
import json
from collections import Counter
from pathlib import Path

from PrepareArt import digest, write_json


def verify(stage, work):
    def read(name):
        return json.loads((work / name).read_bytes())

    receipt = read("residency.json")
    keys = read("side.json")["Keys"]
    trace = read("timings.json")
    if (
        receipt["stage"] != digest(stage / "Manifest.json")
        or receipt["exe"] != digest(stage / "AntRuntime.exe")
        or not trace["success"]
        or not trace["renderFeatures"]["vt"]
        or receipt["routeSHA256"] != digest(work / "side.json")
    ):
        raise ValueError("Missing VT trace or mismatched package and camera")
    if any(
        {k: v for k, v in key.items() if k != "Frame"} != {k: v for k, v in keys[0].items() if k != "Frame"}
        for key in keys
    ):
        raise ValueError("The seam check needs a stationary camera")
    rows = [f for f in trace["renderFeatures"]["frames"] if f["virtualResources"]["feedbackFrame"]]
    if not rows or rows[-1]["frame"] != keys[-1]["Frame"]:
        raise ValueError("Incomplete trace")
    # Use the actual feedback sequence rather than the presentation index.
    # The trace may subsample frames. Test all eight phases after warmup.
    tail = [f for f in rows if f["frame"] > keys[-1]["Frame"] - 240]
    phases = Counter()
    misses = []
    for row in tail:
        pages = row["virtualResources"]
        if (
            not row["temporal"]["validHistory"]
            or not row["temporal"]["enabled"]
            or not pages["textureFeedbackPages"]
        ):
            raise ValueError("Replay requires live temporal history and VT feedback")
        phases[pages["feedbackFrame"] % 8] += 1
        if pages["textureMissingPages"]:
            misses.append([row["frame"], pages["textureMissingPages"]])
    if len(phases) != 8 or min(phases.values()) < 2:
        raise ValueError("Not enough samples across the eight projection offsets")
    if any(f["virtualResources"]["streamFailedPages"] for f in rows):
        raise ValueError("Failed page reads")
    return dict(
        stage=receipt["stage"],
        route=receipt["routeSHA256"],
        samples=len(rows),
        lateSamples=len(tail),
        phaseCounts=dict(sorted(phases.items())),
        lateMisses=misses,
        cleanTail=receipt["cleanTailSamples"],
        passed=not misses,
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True, help="A completed VerifyCoachwork output")
    parser.add_argument("--report", type=Path, required=True)
    options = parser.parse_args()
    result = verify(options.stage, options.work)
    write_json(options.report, result)
    print(json.dumps(result))
    if not result["passed"]:
        raise SystemExit("A stationary view still reports missing VT pages")
