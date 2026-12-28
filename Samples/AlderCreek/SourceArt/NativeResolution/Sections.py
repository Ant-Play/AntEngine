"""Match CPU and GPU scopes to the authored main-street route intervals."""
from collections import defaultdict
from statistics import mean
from pathlib import Path
import json

from PrepareArt import digest

ROUTE = Path(__file__).resolve().parents[2] / "Acceptance/TownCadenceCameras.json"
NAMES = {
    "cpu": {"ExecuteRenderGraph": "graph", "Record.ScreenOcclusion.CameraDepth": "recordDepth",
            "AcquireCommands": "acquire", "Present": "presentCall", "Prepare.View": "prepareView",
            "Prepare.FinishGI": "prepareGI", "Prepare.FinishFeedback": "waitFeedback",
            "Prepare.DeclarePasses": "declarePasses"},
    "gpu": {"Frame": "gpu", "SwapChainSceneBasePass": "base", "DiffuseGI.TraceProbes": "probes",
            "SwapChainSceneBasePass.SurfaceLighting": "base",
            "DirectionalShadowDepth": "sunDepth", "VirtualShadow.RenderPages": "sunPages",
            "LocalShadow.RenderFaces": "local", "ScreenOcclusion.CameraDepth": "depth",
            "ScreenOcclusion.Radiance": "screen", "SwapChainSceneBasePass.ThinGlass": "glass",
            "Temporal.Resolve": "temporal"}}


def sections(work, summary):
    if summary["costs"]["route"] != digest(ROUTE):
        raise ValueError("Main-street keys do not match")
    keys = json.loads(ROUTE.read_bytes())["Keys"]
    endpoints = [key["Frame"] for key in keys if key["Frame"] >= 120]
    if endpoints[0] != 120 or endpoints[-1] != 600:
        raise ValueError("Expected 480 steady-state intervals")
    data = []
    for i, run in enumerate(summary["runs"]):
        rows = defaultdict(lambda: defaultdict(float))
        for clock, names in NAMES.items():
            path = work/str(i)/f"timing.json.{clock}.trace.json"
            for e in json.loads(path.read_bytes())["traceEvents"]:
                if e.get("ph") == "X" and e.get("name") in names:
                    rows[e["args"]["frame"]][names[e["name"]]] += e["dur"] / 1000
        for frame, dt in enumerate(run["intervalTraceMs"], 121):
            if "gpu" not in rows[frame] or "graph" not in rows[frame]:
                raise ValueError(f"Missing whole-frame scopes in {work}/{i}, frame {frame}")
            rows[frame]["interval"] = dt
        data.append(rows)

    def summarize(begin, end):
        result = dict(first=begin+1, last=end)
        # Attribute passes to the frame that issued the work. The submission
        # interval also includes back pressure from older frames in flight.
        for label, indices in (("before", (0,3)), ("after", (1,2))):
            rows = [data[i][f] for i in indices for f in range(begin+1, end+1)]
            fields = {key for row in rows for key in row}
            result[label] = {name: round(mean(r.get(name, 0) for r in rows), 4) for name in sorted(fields)}
            result[label]["over20ms"] = sum(row["interval"] > 20 for row in rows)
        return result
    return dict(unit="mean milliseconds per frame except over20ms count", overall=summarize(120, 600),
                sections=[summarize(a,b) for a,b in zip(endpoints, endpoints[1:])])
