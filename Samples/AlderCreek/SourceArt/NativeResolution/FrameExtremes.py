"""Verify retained CPU/GPU extremes against the original graphics-queue traces."""
import argparse
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest, write_json
from SourceArt.NativeResolution.Measure import read


def check_run(folder):
    data = read(folder/"timing.json")
    metrics = data["overall"]["metrics"]
    warm = data["mode"]["warmupFrames"]
    cap = data["mode"]["traceFrameLimit"]
    n = metrics["gpuFrame"]["samples"] + warm
    correlation = data["gpuCorrelation"]

    def check(ok, description):
        if not ok:
            raise ValueError(f"{folder} {description}")

    def close(a, b):
        return math.isclose(a, b, rel_tol=1e-8, abs_tol=.00001)

    check(correlation["matched"] == n and not any(correlation[k] for k in
          ("truncated", "unmatched", "evicted", "awaitingCompletion")), "incomplete GPU timings")
    cpu, gpu = {}, {}
    for kind, dest in (("cpu", cpu), ("gpu", gpu)):
        for event in read(folder/f"timing.json.{kind}.trace.json")["traceEvents"]:
            if event.get("ph") == "X" and "frame" in event["args"]:
                frame = event["args"]["frame"]
                if kind == "gpu" or event["name"] == "Present":
                    dest.setdefault(frame, {})[event["name"]] = event

    trace_end = min(n, cap)
    check(all("Present" in cpu.get(i, {}) and "Frame" in gpu.get(i, {})
              for i in range(1, trace_end+1)), "incomplete prefix traces")
    detail = data["frameExtremes"]
    rows, frames = detail["intervals"], detail["gpu"]
    for label, samples, field in (("presentInterval", rows, "intervalMs"), ("gpuFrame", frames, "gpuMs")):
        check(len(samples) == min(n-warm, 16) and len({s["frame"] for s in samples}) == len(samples)
              and all(warm < s["frame"] <= n for s in samples), f"invalid {label} frame set")
        durations = [s[field] for s in samples]
        check(durations == sorted(durations, reverse=True) and close(durations[0], metrics[label]["maxMs"]),
              f"wrong {label} peak")

    def returned(frame):
        e = cpu[frame]["Present"]
        return e["ts"] + e["dur"]

    def gpu_sample(sample):
        number = sample["frame"]
        passes = sample["passes"]
        check(0 < number <= n and not sample["truncated"] and len(passes) == 4 and
              all(a["ms"] >= b["ms"] for a, b in zip(passes, passes[1:])) and
              all(p["name"] != "Frame" and p["ms"] >= 0 and p["offsetMs"] >= 0 and
                  p["ms"] + p["offsetMs"] <= sample["gpuMs"] + .00001 for p in passes),
              f"inconsistent GPU ranges for {number}")
        if number > cap:
            return
        events = gpu[number]
        anchor = events["Frame"]
        check(sample["fence"] == anchor["args"]["fence"] and close(sample["gpuMs"], anchor["dur"]*.001),
              f"GPU frame or fence mismatch at {number}")
        for p in passes:
            e = events[p["name"]]
            check(close(p["ms"], e["dur"]*.001) and close(p["offsetMs"], (e["ts"]-anchor["ts"])*.001),
                  f"GPU pass mismatch at {number}")

    for frame in frames:
        gpu_sample(frame)
    paired = 0
    for row in rows:
        i, target, current = row["frame"], row["waitTarget"], row["submitted"]
        pair = row["slowestPending"]
        check(current and current["frame"] == i and current["fence"] == row["fence"],
              f"submitted frame mismatch at {i}")
        gpu_sample(current)
        if "returnWallMs" in row:
            check(row["returnWallMs"] >= row["intervalMs"] and
                  (i > cap or close(row["returnWallMs"], returned(i)*.001)), f"clock mismatch at {i}")
        if i <= cap:
            check(close(row["intervalMs"], (returned(i)-returned(i-1))*.001) and
                  cpu[i]["Present"]["args"]["fence"] == row["fence"], f"interval mismatch at {i}")
        if not row["waitFence"]:
            check(target is None and pair is None and row["fenceWaitMs"] == 0, f"invented wait at {i}")
            continue
        check(row["completedBeforeAcquire"] < row["waitFence"] < row["fence"], f"invalid queue order at {i}")
        # Other command lists can use the same queue without frame timestamps.
        # Never guess a frame number for those submissions.
        if target:
            gpu_sample(target)
            check(target["fence"] == row["waitFence"] and target["frame"] < i and pair and
                  pair["gpuMs"] >= target["gpuMs"], f"incorrect waited submission at {i}")
            paired += 1
        if pair:
            gpu_sample(pair)
            check(row["completedBeforeAcquire"] < pair["fence"] <= row["waitFence"]
                  and pair["frame"] < i, f"unrelated GPU frame linked at {i}")

    if n <= cap:
        for samples, key, values in (
                (rows, "intervalMs", [(returned(i)-returned(i-1))*.001 for i in range(warm+1, n+1)]),
                (frames, "gpuMs", [gpu[i]["Frame"]["dur"]*.001 for i in range(warm+1, n+1)])):
            check(all(close(s[key], expected) for s, expected in zip(samples, sorted(values, reverse=True))),
                  f"incorrect ranking of {key}")
    metrics_after = [r for r in data["renderFeatures"]["frames"] if r["frame"] > warm]
    check(all(not r["virtualResources"]["streamFailedPages"] for r in metrics_after),
          "virtual page read failure")
    return dict(frames=n, traceLimit=cap, warmup=warm, retained=len(rows), waits=sum(bool(r["waitFence"]) for r in rows),
                linked=paired, lateIntervals=sum(s["frame"] > cap for s in rows),
                lateGpu=sum(s["frame"] > cap for s in frames), worstInterval=rows[0], worstGpu=frames[0],
                timing=digest(folder/"timing.json"))


def review_extremes(root):
    results = {}
    for route in ("street", "district"):
        table = results[route] = {}
        for size in ("1080", "1440", "2160"):
            group = table[size] = []
            for name in ("matrix", "recheck"):
                for run in (1, 2):
                    path = root/name/route/size/str(run)
                    group.append(dict(path=path.relative_to(root).as_posix(), **check_run(path)))
    return results


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("run", type=Path)
    args.add_argument("--output", type=Path)
    options = args.parse_args()
    sample = check_run(options.run)
    if options.output:
        write_json(options.output, sample)
    print("Verified", sample["frames"], "frames", sample["linked"], "matched waits in retained intervals")
