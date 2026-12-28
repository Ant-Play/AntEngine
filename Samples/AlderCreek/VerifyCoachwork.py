"""Cold-start the bakery angle and measure the time to fine page residency at the actual window size."""
import argparse
import json
from pathlib import Path

from PrepareArt import digest, environment, run, write_json
from TownLayout import route_key
from VerifyTown import path_for, runtime_result


def audit(stage, work, resolution):
    work.mkdir(exist_ok=True, parents=True)
    # Preserve the original 1200-frame observations, including the passing tram.
    # Allow another stationary window after foreground occluders have cleared.
    frames=[1,60,120,240,480,720,960,1050,1200,1320,1440]
    route=work/"side.json"
    keys=[dict(route_key(i,(.49,-7.688,1.31),(.44,-4.08,.654)),FovY=55) for i in (1,frames[-1])]
    write_json(route, {"Version":1, "Keys":keys})
    args=[stage/"AntRuntime.exe","--rhi=d3d12","--render-hidden","--wait-regions","--photo-mode",
          "--render-hz=60","--pace-render","--resolution="+resolution,"--frames="+str(frames[-1]),
          "--lighting-preset=afternoon","--region-route="+str(route),"--log="+str(work/"engine.log"),
          "--timings="+str(work/"timings.json"),"--save="+str(work/"slot.json"),
          "--frame-capture="+str(work/"town.ppm"),"--capture-frames="+",".join(map(str,frames))]
    run(args,work/"console.log",work,environment(work))
    rr=runtime_result(work/"console.log")
    log=json.loads((work/"timings.json").read_bytes())
    if not rr["success"] or rr["presented"]!=frames[-1] or not log["success"]:
        raise RuntimeError("The full residency route did not complete")
    trace=log["renderFeatures"]
    if not all(trace[k] for k in ("vg","vt","vsm")):
        raise RuntimeError("The probe must exercise VG, VT and VSM together")
    data=[]
    for row in trace["frames"]:
        v=row["virtualResources"]
        if not v["feedbackFrame"]:
            continue
        if v["streamFailedPages"]:
            raise RuntimeError(f"Page read failure at frame {row['frame']}")
        data.append({"frame":row["frame"],"feedback":v["feedbackFrame"],
                     "vgFallback":v["geometryFallbackClusters"],"vtMissing":v["textureMissingPages"],
                     "vgPages":v["geometryResidentPages"],"vtPages":v["textureResidentPages"],
                     "virtualTriangles":v["geometrySelectedTriangles"],"ordinaryTriangles":row["nonVirtualSurfaceTriangles"],
                     "vsmRendered":row["vsm"]["renderedPages"],"vsmReused":row["vsm"]["reusedPages"],
                     "localMemory":row["dxgiLocalBytes"]})
    if not data or not data[-1]["vgPages"] or not data[-1]["vtPages"]:
        raise RuntimeError("The route produced no page residency data")
    # The runtime subsamples long traces. Only claim convergence across recorded samples.
    last_miss=max((i for i,row in enumerate(data) if row["vgFallback"] or row["vtMissing"]),default=-1)
    settled=data[last_miss+1:]
    result={"stage":digest(stage/"Manifest.json"),"exe":digest(stage/"AntRuntime.exe"),"resolution":resolution,
            "routeSHA256":digest(route),"samples":len(data),"firstSettledSample":settled[0]["frame"] if settled else None,
            "cleanTailSamples":len(settled),"final":data[-1],"peakLocalBytes":max(x["localMemory"] or 0 for x in data),
            "frames":[{"frame":i,"sha256":digest(path_for(work,i,frames[-1]))} for i in frames]}
    write_json(work/"page-series.json",data)
    write_json(work/"residency.json",result)
    return result


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage",type=Path,required=True)
    parser.add_argument("--work",type=Path,required=True)
    parser.add_argument("--resolution",default="2560x1440")
    args=parser.parse_args()
    print(json.dumps(audit(args.stage.resolve(strict=True),args.work.resolve(),args.resolution),ensure_ascii=False))
