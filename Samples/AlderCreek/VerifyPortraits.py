"""Collect repeatable face, grip and release readbacks from a staged Alder Creek player."""
import argparse
import math
import json
import sys
from pathlib import Path
from PrepareArt import digest, environment, run, write_json
from VerifyTown import runtime_result, path_for, ppm, save_png
from TownLayout import route_key
from TownRoutes import VIEWPOINTS

HEIGHT = {"nora":1.570,"june":1.536,"tess":1.648}


def shoot(stage, folder, artist, preset, service=False):
    folder.mkdir(parents=True)
    subjects = json.loads((stage/"Game/Tours/Subjects.json").read_bytes())["Shots"]
    target = subjects[artist]
    ident = target["Subject"]["Actor"]
    base = VIEWPOINTS[artist]
    height = HEIGHT[artist]
    keys, times = [], {}
    def view(frame, fovy, eye, focus):
        keys.append(dict(route_key(frame, *base), FovY=fovy,
                         Subject=dict(Actor=ident,EyeOffset=eye,FocusOffset=focus)))
    if service:
        view(1,47,[-.88,1.21,1.43],[-.302,0,1.10])
        view(300,47,[-.88,1.21,1.43],[-.302,0,1.10])
        times = {"service-"+str(i):i for i in range(30,280,4)}
    else:
        # Eye-to-eye distances compensate for the head's forward offset from the root.
        clock=target["Schedule"]
        # Recover the exact authored cycle even in a development build whose
        # exported camera table still reflects an earlier route length.
        region="DinerInterior" if artist=="nora" else "CinemaQuarter"
        package=json.loads((stage/"Manifest.json").read_bytes())
        source=next(a for a in package["Assets"] if a["LogicalPath"].endswith("/"+region+".antscene"))
        record=json.loads((stage/source["File"]["Path"]).read_bytes())
        entity=next(a for a in record["Actors"] if a["Id"]==ident)
        props=[{p["Name"]:p["Value"] for p in c["Properties"]}for c in entity["Components"]]
        fields={p["FieldId"]:p["Value"]for p in props if "FieldId" in p}
        duration=math.hypot(fields["walkX"],fields["walkY"])/fields.get("speed",1.05)
        period=fields.get("restSeconds",3.5)+fields.get("workSeconds",5)+2*duration
        rest=round(((-clock["Offset"])%period)*60)
        if rest<70:rest+=round(period*60)
        view(1,24,[-.92,.035,height+.011],[-.10,0,height-.018])
        times["front"]=rest+33
        mid = rest+round({"nora":.716,"june":.66,"tess":.56}[artist]*120)
        for step in (-6,-4,-2,0,2,4,6):
            times[f"lid{step:+d}"]=mid+step
        view(mid+8,32,[-1.392,.787,height+.09],[-.10,0,height-.12])
        times["three-quarter"]=mid+50
        view(mid+54,57,[-2.82,-.58,1.37],[-.06,0,1.05])
        times["passing"]=mid+158
        view(max(times.values()),57,[-2.82,-.58,1.37],[-.06,0,1.05])
    last = max(times.values())
    route = folder/"cameras.json"
    write_json(route,dict(Version=1,Keys=keys))
    log=folder/"console.log"
    args=[stage/"AntRuntime.exe","--rhi=d3d12","--render-hidden","--wait-regions","--render-hz=60","--photo-mode",
          "--resolution=1920x1080","--frames="+str(last),"--lighting-preset="+preset,
          "--log="+str(folder/"player.log"),"--save="+str(folder/"test.save.json"),"--timings="+str(folder/"timings.json"),
          "--region-route="+str(route),"--frame-capture="+str(folder/"town.ppm"),
          "--capture-frames="+",".join(str(i) for i in sorted(times.values()))]
    run(args,log,folder,environment(folder))
    result=runtime_result(log)
    assert result["success"] and result["presented"]==last and not result["additiveRegions"]["failures"]
    rec=json.loads((folder/"timings.json").read_bytes())
    frames=rec["renderFeatures"]["frames"]
    assert all(z["subjectResolved"] and z["subject"]==ident for z in frames)
    changes=[event for event in result["gameplay"]["events"] if event["name"]=="ResidentActivity" and event["subject"]==ident]
    shots={}
    for label,tick in times.items():
        file=path_for(folder,tick,last)
        width,height,pixels=ppm(file)
        assert (width,height)==(1920,1080)
        save_png(folder/(label+".png"),width,height,pixels)
        state=next((x for x in reversed(changes)if x["step"]<=tick),None)
        clip=json.loads(state["value"])["clip"] if state else None
        shots[label]=dict(tick=tick,file=file.name,sha256=digest(file),clip=clip)
    report=dict(source=digest(stage/"Manifest.json"), actor=ident, preset=preset,
                route=digest(route), player=digest(stage/"AntRuntime.exe"), shots=shots,
                peakSkinnedMotion=max(f["temporal"].get("motionSkinnedSections",0) for f in frames))
    write_json(folder/"captures.json",report)
    if not service:
        if shots["front"]["clip"]!="Idle":raise RuntimeError(f"Wrong portrait animation at {folder}")
    elif shots["service-110"]["clip"]!="ServeTray":raise RuntimeError(f"Tray animation missing at {folder}")
    print(artist, preset, len(times), "GPU readbacks", report["peakSkinnedMotion"], flush=True)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage",type=Path,required=True)
    p.add_argument("--work",type=Path,required=True)
    p.add_argument("--people",nargs="+",choices=(*HEIGHT.keys(),"service"),default=["nora","service","june","tess"])
    p.add_argument("--preset",choices=("afternoon","blue-hour"),default="afternoon")
    opts=p.parse_args()
    for who in opts.people:
        shoot(opts.stage.resolve(),opts.work.resolve()/who,"nora" if who=="service" else who,opts.preset,who=="service")
