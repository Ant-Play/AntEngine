"""Measure the same 1080p street-to-diner route with different recording and memory policies."""

import argparse
import json
from pathlib import Path

from PrepareArt import digest, environment, run, write_json
from TownLayout import route_key
from VerifyTown import runtime_result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--resolution", default="1920x1080")
    parser.add_argument("--pace", action="store_true", help="Pace presentation to the 60 Hz simulation rate")
    parser.add_argument("--timings-only", action="store_true", help="Skip the separate frame-report recording")
    parser.add_argument("--modes", nargs="+", choices=["normal", "uncached", "placed", "aliased", "full-baseline"],
                        default=["normal", "uncached", "placed", "aliased", "full-baseline"])
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    # The first 120 frames warm PSOs, streaming and the probe field before measuring the same walk.
    route = work / "camera.json"
    keys = [(1, (3.4, -1.65, 1.76), (0, -12.5, 4.2)), (120, (3.4, -1.65, 1.76), (0, -12.5, 4.2)),
          (175, (7.8, -1.3, 1.66), (14, .15, 2.0)), (270, (14, -1.03, 1.60), (13.4, 3.35, 1.27)),
          (322, (14.1, 1.5, 1.61), (12.2, 4.4, 1.32)), (360, (14.1, 1.5, 1.61), (12.2, 4.4, 1.32))]
    write_json(route, {"Version": 1, "Keys": [route_key(frame, eye, look) for frame, eye, look in keys]})
    figures = {}
    for mode in args.modes:
        stage = (args.reference if mode == "full-baseline" else args.stage).resolve()
        directory = work / mode
        directory.mkdir(parents=True, exist_ok=True)
        env = environment(work)
        env.pop("ANT_RHI_DISABLE_MESH_STATE_CACHE", None)
        if mode == "uncached":
            env["ANT_RHI_DISABLE_MESH_STATE_CACHE"] = "1"
        memory = mode if mode in ("placed", "aliased") else "committed"
        policy = directory / "config.json"
        rendering = json.loads((stage / "Game/rendering.json").read_text(encoding="utf-8-sig"))
        rendering["TransientMemory"] = memory
        write_json(policy, rendering)
        cmd = [stage / "AntRuntime.exe", "--rhi=d3d12", "--render-hz=60", "--frames=360",
             "--resolution=" + args.resolution, "--region-route=" + str(route), "--wait-regions",
             "--timings=" + str(directory / "timings.json"), "--render-overrides=" + str(policy),
             "--save=" + str(directory / "benchmark.save.json")]
        if mode == "full-baseline":
            cmd.extend(("--gi=off", "--vt=off", "--vsm=off", "--vg=off"))
        if args.pace:
            cmd.append("--pace-render")
        log = directory / "runtime.log"
        run(cmd, log, directory, env)
        result = runtime_result(log)
        if not result["success"] or result["presented"] != 360:
            raise RuntimeError(mode + " incomplete")
        timing = json.loads((directory / "timings.json").read_text(encoding="utf-8-sig"))
        report = None
        if not args.timings_only:
            diagnostic = [arg for arg in cmd if not str(arg).startswith("--timings=")] + ["--frame-report"]
            detail = directory / "recording.log"
            run(diagnostic, detail, directory, env)
            report = next(json.loads(line.split(" ", 1)[1]) for line in reversed(detail.read_text(encoding="utf-8").splitlines())
                          if line.startswith("AntRenderFrameReport "))
        figures[mode] = {"stage": digest(stage / "Manifest.json"), "adapter": timing["adapter"], "mode": timing["mode"],
                       "draws": result["draws"], "overall": timing["overall"], "frameReport": report}
        write_json(work / "results.json", figures)
        metrics = timing["overall"]["metrics"]
        print(mode, "CPU p95", metrics["cpuCriticalToSubmit"]["p95Ms"], "GPU p95", metrics["gpuFrame"]["p95Ms"], flush=True)


if __name__ == "__main__":
    main()
