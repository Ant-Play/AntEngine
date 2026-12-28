"""R33 isolated replay of the diner return, the unchanged street, and a long 1440p stream."""
import argparse
import csv
import re
import os
from pathlib import Path
import sys

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from PrepareArt import digest, write_json, environment, run
from VerifyTown import runtime_result
from SourceArt.NativeResolution.AdapterMonitor import inspect, monitor
from SourceArt.NativeResolution.Cadence import START, intervals, summary
from SourceArt.NativeResolution.FrameExtremes import check_run
from SourceArt.NativeResolution.Measure import read, verify_run
from SourceArt.NativeResolution.ReturnLeg import describe, route_and_window
from SourceArt.NativeResolution.RoundTrip import shuttle, check, slowest_views


def sample(path, stage, route, size, wait, gpu):
    profile = path/"profile.json"
    if not profile.exists():
        if gpu is None:
            raise ValueError(f"Missing profile {path}")
        path.parent.mkdir(parents=True, exist_ok=True)
        with monitor(path, gpu):
            verify_run(stage, route, path, size, wait)
    else:
        verify_run(stage, route, path, size, wait)
    data = read(path/"timing.json")
    t = data["renderFeatures"]
    if (not data["success"] or data["droppedAdditiveRegionChanges"]
            or not all(t[k] for k in ("vt","vg","vsm","gi"))):
        raise ValueError(f"Invalid render at {path}")
    return data


def device_key(data):
    return data["adapter"], data["driver"], {k:v for k,v in data["renderFeatures"].items() if k!="frames"}


def run_pair(before, after, work, route, mode, first, last, gpu):
    rows, series = [], []
    device = None
    for i, stage in enumerate((before, after, after, before)):
        path = work/mode/str(i)
        trace = sample(path, stage, route, "3840x2160", mode=="street", gpu)
        if device is not None and device != device_key(trace):
            raise ValueError("Device or quality changed during measurement")
        device = device_key(trace)
        row = intervals(path, trace, i in (1,2))
        timing = summary([row])
        series.append(row)
        detail = describe(path,first,last)
        rows.append(dict(manifest=digest(stage/"Manifest.json"), summary=timing, detail=detail,
                         profile=digest(path/"profile.json"), accepted=trace["overall"]["acceptedPresents"]))
        print(mode,i,round(timing["submissionsPerSecond"],2),round(1000*(last-first+1)/detail["elapsedMs"],2),
              timing["maxMs"], flush=True)
    result=dict(route=digest(route), first=first, last=last, raw=rows,
                adapter=device[0], driver=device[1], quality=device[2])
    for label, order in (("before",(0,3)),("after",(1,2))):
        span = [series[i][first-START-1:last-START] for i in order]
        result[label] = dict(whole=summary([series[i] for i in order]), selected=summary(span))
        for name in ("cpu","gpu"):
            result[label][name]={k:sum(rows[i]["detail"][name][k] for i in order)/2 for k in rows[0]["detail"][name]}
    return result


def long_stream(stage, folder, route, gpu):
    trace = sample(folder,stage,route,"2560x1440",False,gpu)
    samples = trace["renderFeatures"]["frames"]
    ds = intervals(folder,trace,True)
    length = shuttle()[1]*2
    if len(ds)+START != 5*length:
        raise ValueError("Unexpected sustained route length")
    endpoints = [next(s for s in reversed(samples) if s["frame"]<=end)
                 for end in range(length,5*length+1,length)]
    for end in range(length,5*length+1,length):
        if not any(s["activeRegions"]>=3 and end-length<s["frame"]<=end for s in samples):
            raise ValueError("Missing district visit")
    dev= device_key(trace)
    return dict(manifest=digest(stage/"Manifest.json"),route=digest(route), summary=summary([ds]),
                adapter=dev[0],driver=dev[1],quality=dev[2],accepted=trace["overall"]["acceptedPresents"],
                pool=[s["transientPool"] for s in endpoints], gpuBytes=[s["dxgiLocalBytes"] for s in endpoints],
                hitches=[dict(frame=i+START+1,ms=v) for i,v in enumerate(ds) if v>50],
                monitor=inspect(folder), extremes=check_run(folder))


def logged_session(stage, root, baseline, collect):
    # The player CSV counts only accepted presents. A hidden swap chain may
    # have none, so audit its independent submission clock as well.
    dest = root/"checked/player-clocks"
    route = baseline/"matrix/district/1440/DistrictCameras.json"
    if read(route)["Keys"] != shuttle()[0]["Keys"][:len(read(route)["Keys"])]:
        raise ValueError("Different district camera keys")
    receipt = dest/"result.json"
    if collect and not receipt.exists():
        dest.mkdir(exist_ok=False,parents=True)
        write_json(dest/"settings.json",dict(version=1,volume=0))
        run([stage/"AntRuntime.exe","--rhi=d3d12","--render-hidden","--present-hz=60",
             "--resolution=2560x1440","--frames=1536","--region-route="+str(route),
             "--log="+str(dest/"runtime.log"),"--save="+str(dest/"save.json"),
             "--frame-times="+str(dest/"player.csv"),"--timings="+str(dest/"timing.json")],dest/"run.log",dest,environment(dest))
    state=runtime_result(dest/"run.log")
    with (dest/"player.csv").open(encoding="utf-8") as stream:
        frames=list(csv.DictReader(stream))
    timing=read(dest/"timing.json")
    accepted=[int(v["frame"]) for v in frames]
    if (not state["success"] or state["presented"]!=1536 or state["presentMode"]["presentHz"]!=60
            or not timing["success"] or timing["overall"]["submittedFrames"]!=1536
            or not timing["mode"]["paced"] or timing["mode"]["presentHz"]!=60
            or (timing["mode"]["lastRenderWidth"], timing["mode"]["lastRenderHeight"])!=(2560,1440)
            or len(accepted)!=timing["overall"]["acceptedPresents"]
            or accepted!=sorted(set(accepted)) or any(f<1 or f>1536 for f in accepted)):
        raise ValueError("Incomplete player session")
    dt=intervals(dest,timing,True)
    log=(dest/"runtime.log").read_text(encoding="utf-8",errors="replace")
    stalls=[int(x) for x in re.findall(r"Frame stall frame=(\d+) ",log)]
    if (not all(f in accepted for f in stalls) or "executableSHA256="+digest(stage/"AntRuntime.exe") not in log
            or "EndPlay success=true" not in log):
        raise ValueError("Inconsistent player log")
    result=dict(measurement=summary([dt],True),stalls=stalls,route=digest(route),log=digest(dest/"runtime.log"),
                accepted=len(accepted),timing=digest(dest/"timing.json"),
                csv=digest(dest/"player.csv"),manifest=digest(stage/"Manifest.json"))
    if collect and not receipt.exists():
        write_json(receipt,result)
    if read(receipt)!=result:
        raise ValueError("Changed player session")
    return result


def measure(root, baseline, gpu=None, release=None):
    before, after = [path/"delivery/PortableStage" for path in (baseline,release or root)]
    if digest(before/"Game/rendering.json")!=digest(after/"Game/rendering.json") or before==after:
        raise ValueError("Mismatched rendering configurations")
    route, first, last, window = route_and_window(baseline/"trips")
    source = baseline/"return-leg/cameras.json"
    if read(source)!=route:
        raise ValueError("Return route changed")
    district=root/"shuttle.json"
    if gpu is not None and not district.exists():
        write_json(district,shuttle()[0])
    if read(district)!=shuttle()[0]:
        raise ValueError("District route changed")
    work = root/"pairs"
    result = dict(window=window, player=logged_session(after,root,baseline,gpu is not None),
        diner=run_pair(before,after,work,source,"diner",first,last,gpu),
        street=run_pair(before,after,work,SAMPLE/"Acceptance/TownCadenceCameras.json","street",121,600,gpu),
        stream=dict(before=long_stream(before,root/"ref2k",district,gpu),
                    after=long_stream(after,root/"stress2k",district,gpu)))
    for row in (result["street"], *result["stream"].values()):
        for k in ("adapter","driver","quality"):
            if row[k]!=result["diner"][k]:
                raise ValueError(f"Different {k} in a timing group")
    return result


def verify(root, baseline):
    evidence=measure(root,baseline)
    if read(root/"checked/measurement.json")!=evidence:
        raise ValueError("Different measurement")
    rt=check(root/"delivery/PortableStage",root/"trips")
    if (read(root/"trips/summary.json")!=rt or rt["settings"]!=evidence["street"]["quality"]
            or any(rt[k]!=evidence["street"][k] for k in ("adapter","driver"))):
        raise ValueError("Invalid 4K round trip")
    rt["windows"]=slowest_views(root/"trips",rt["trips"])
    evidence["roundTrip"]=rt
    return evidence


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    for label in ("work","baseline"):
        parser.add_argument("--"+label,type=Path,required=True)
    parser.add_argument("--monitor-gpu",type=int,required=True)
    parser.add_argument("--release",type=Path,help="Read the candidate from a separate release directory")
    args=parser.parse_args()
    if any(v for k,v in os.environ.items() if k.startswith(("ANT_RENDER_", "ANT_D3D12_"))):
        raise ValueError("Clear renderer overrides before profiling")
    work=args.work.resolve(strict=True)
    release=args.release.resolve(strict=True) if args.release else work
    readings=measure(work,args.baseline.resolve(strict=True),args.monitor_gpu,release)
    write_json(work/"checked/measurement.json",readings)
    print(readings["stream"]["after"]["summary"])
