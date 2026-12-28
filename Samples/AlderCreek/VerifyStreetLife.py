"""Check the moving service, stop sequence and player priority using a normal bounded player."""
from pathlib import Path
from collections import Counter
import argparse
import json
from PrepareArt import digest,environment,run,write_json
from VerifyTown import runtime_result
from VerifyTerrain import waypoint


def read(path):
    return json.loads(path.read_bytes())


def crossing():
    def spot(label,feet,event=None):
        options=dict(TimeoutSeconds=32,Radius=.12,HeightTolerance=.19,LookAt=[-6.49,18.0,1.36])
        if event:
            options["ExpectEvent"]={"Name":event}
        return waypoint(label,feet,**options)
    return dict(Version=1,Waypoints=[
        spot("Walk to east crossing",[-11.85,8.5,.021]),
        spot("Wait on the centre rail",[-6.49,8.5,-.112],"RailYield"),
        spot("Leave the track",[-1.24,8.5,.021],"RailClear"),
        spot("Wait for the west terminus",[-1.24,8.5,.021],"RailStop"),
        spot("Watch the return departure",[-1.24,8.5,.021],"RailDeparture"),
        spot("Wait for eastbound service",[-1.24,8.5,.021],"RailStop"),
    ])


def verify(stage,folder,backend):
    folder.mkdir(parents=True,exist_ok=False)
    manifest=read(stage/'Manifest.json')
    actor=next(z for z in manifest['Assets']if z['LogicalPath'].endswith('/Startup.antscene'))
    scene=read(stage/actor['File']['Path'])
    ids={v['Label']:v['Id']for v in scene['Actors']}
    tram=ids['Alder Creek Electric 7']
    people=[ids[w+' along the shopfronts']for w in ('Jean','Iris')]
    track=crossing()
    write_json(folder/'crossing.json',track)
    write_json(folder/'settings.json',dict(version=1,volume=0))
    cmd=[stage/'AntRuntime.exe','--rhi='+backend,'--render-hidden','--frames=10000','--render-hz=60','--wait-regions',
         '--resolution=1920x1080','--walk-route='+str(folder/'crossing.json'),'--walk-report='+str(folder/'walk.json'),
         '--log='+str(folder/'engine.log'),'--save='+str(folder/'player.save.json'),'--record='+str(folder/'actions.json')]
    if backend=='null':
        cmd+=['--gi=off','--vg=off','--vt=off','--vsm=off']
    else:
        cmd+=['--timings='+str(folder/'timing.json'),'--frame-times='+str(folder/'times.csv')]
    run(cmd,folder/'console.log',folder,environment(folder))
    rr=runtime_result(folder/'console.log')
    w=read(folder/'walk.json')
    assert rr['success']and not rr['additiveRegions']['failures']
    assert w['complete'] and w['completed']==len(track['Waypoints'])and all(p['grounded']and p['passed']for p in w['waypoints'])
    seq=[(e['name'],e['step'],e['value']) for e in rr['gameplay']['events'] if e['subject']==tram]
    stops=[s[2]for s in seq if s[0]=='RailStop']
    assert stops==['Redbird','Mill','Redbird'],seq
    y,=(step for e,step,_ in seq if e=='RailYield')
    c,=(step for e,step,_ in seq if e=='RailClear')
    assert c>y+12 and not any(e=='RailMotionFailed' for e,_,_ in seq)
    windows=Counter(v['subject']for v in rr['gameplay']['events']if v['name']=='WindowStop')
    assert all(windows[p]>=2 for p in people)
    report=dict(package=digest(stage/'Manifest.json'),player=digest(stage/'AntRuntime.exe'),backend=backend,
                track=digest(folder/'crossing.json'),actions=digest(folder/'actions.json'),rail=tram,events=seq,
                yieldSteps=c-y,shopStops=dict(windows),waypoints=w['completed'],steps=rr['gameplay']['fixedSteps'])
    write_json(folder/'receipt.json',report)
    print('Passed',backend,stops,'yield',c-y,'steps',dict(windows),flush=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',required=True,type=Path)
    parser.add_argument('--work',required=True,type=Path)
    parser.add_argument('--backend',choices=['null','d3d12'],default='null')
    args=parser.parse_args()
    verify(args.stage.resolve(),args.work.resolve(),args.backend)

