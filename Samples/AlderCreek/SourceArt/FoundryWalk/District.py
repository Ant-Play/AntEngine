"""A continuous benchmark route for the R25 shop windows, dining room and ticket lobby.

This path moves the camera, not the player. Use VerifyStreet and VerifyActivities
for collision, traversal and gameplay coverage.
"""
import argparse
import json
from pathlib import Path
import statistics
import sys

HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE.parents[1]))
from TownLayout import route_key
from PrepareArt import digest, write_json
from SourceArt.Watershed.Profile import profile



KEYS=[
    (1,(-2.14,-3.167,1.63),(-.44,.14,1.56)),
    (120,(-2.14,-3.167,1.63),(-.44,.14,1.56)),
    (193,(.782,-2.406,1.62),(2.224,.567,1.349)),
    (258,(3.715,-2.839,1.632),(4.566,-.35,1.261)),
    (339,(6.602,-3.597,1.565),(9.16,.28,1.994)),
    (397,(9.628,-3.514,1.577),(12.467,.154,1.723)),
    (480,(13.866,-1.816,1.616),(14.023,1.32,1.45)),
    (545,(13.998,.928,1.616),(13.75,4.45,1.573)),
    (622,(14.028,3.709,1.615),(10.456,4.054,1.38)),
    (692,(13.539,5.655,1.62),(13.677,7.695,1.414)),
    (753,(14.272,4.98,1.61),(17.46,4.15,1.394)),
    (818,(14.062,2.059,1.613),(14.184,-.104,1.45)),
    (880,(14.001,-1.07,1.63),(12.332,-5.911,1.415)),
    (991,(9.156,-3.551,1.613),(3.52,-12.52,2.424)),
    (1076,(8.34,-7.192,1.486),(5.178,-12.38,2.142)),
    (1152,(7.437,-10.414,1.618),(7.647,-12.943,1.689)),
    (1231,(3.228,-10.951,1.624),(1.02,-13.218,2.48)),
    (1315,(2.231,-13.074,1.611),(1.496,-16.936,1.57)),
    (1398,(2.053,-16.461,1.601),(-.51,-19.43,1.675)),
    (1465,(.383,-17.173,1.592),(.05,-19.813,1.689)),
    (1536,(-1.812,-16.105,1.579),(-4.65,-19.808,1.93))]
AREAS={'storefronts':(120,480),'diner':(480,880),'crossing':(880,1231),'cinema':(1231,1536)}


def cameras(keys):
    return dict(Version=1, Keys=[dict(route_key(frame, p, t), FovY=61) for frame, p, t in keys])


def section(a, b):
    # Reuse the same poses, tangents and sample spacing. Warm up the first pose
    # for each visit so every segment fits within the native CPU event limit.
    keys = [(frame - a + 120, eye, target) for frame, eye, target in KEYS if a <= frame <= b]
    if keys[0][0] != 120 or keys[-1][0] != b - a + 120 or keys[-1][0] > 600:
        raise ValueError("Segment must begin and end at authored keys and fit the trace")
    return cameras([(1, *keys[0][1:]), *keys])


def measure(stage, route, folder, *, wait_regions=True):
    previous = folder / "profile.json"
    rec = json.loads(previous.read_bytes()) if previous.exists() else profile(
        stage, route, folder, wait_regions=wait_regions)
    if (rec.get("waitRegions", True) != wait_regions or rec["manifest"] != digest(stage / "Manifest.json")
            or rec["route"] != digest(route)
            or rec["exe"] != digest(stage / "AntRuntime.exe") or rec["warmup"] != 120
            or rec["frames"] != json.loads(route.read_bytes())["Keys"][-1]["Frame"]
            or rec["submission"]["intervals"] != rec["frames"] - rec["warmup"]):
        raise ValueError(f"Mismatched profile at {folder}")
    return rec


def run(before, after, work):
    route = work / "DistrictCameras.json"
    write_json(route, cameras(KEYS))
    sections = {}
    for name, bounds in AREAS.items():
        sections[name] = work / (name + ".json")
        write_json(sections[name], section(*bounds))
    builds = (before, after, after, before)
    samples = []
    for i, stage in enumerate(builds):
        rec = measure(stage, route, work / str(i))
        samples.append(dict(manifest=rec["manifest"], overall=rec["submission"], areas={}))
    for name, path in sections.items():
        for i, stage in enumerate(builds):
            rec = measure(stage, path, work / name / str(i))
            if "submissionsPerSecond" not in rec["submission"]:
                raise ValueError(f"{name} needs a full CPU event timeline")
            samples[i]["areas"][name] = rec["submission"]

    def average(rows):
        return [round(statistics.mean(rows[j][field] for j in indices), 3)
                for indices in ((0, 3), (1, 2)) for field in ("p50Ms", "p95Ms")]

    times = {name: average([s["areas"][name] for s in samples]) for name in AREAS}
    result = dict(route=digest(route), framesPerRun=KEYS[-1][0], warmup=120, hidden=True, areas=AREAS,
                  columns=["R24 p50", "R24 p95", "R25 p50", "R25 p95"],
                  overallMs=average([s["overall"] for s in samples]),
                  separateAreaRoutes={k: digest(v) for k, v in sections.items()},
                  timingsMs=times, samples=samples)
    write_json(work / "district.json", result)
    print("District", result["overallMs"], times, flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--before',required=True,type=Path)
    p.add_argument('--after',required=True,type=Path)
    p.add_argument('--work',required=True,type=Path)
    args=p.parse_args()
    run(args.before.resolve(strict=True),args.after.resolve(strict=True),args.work.resolve())
