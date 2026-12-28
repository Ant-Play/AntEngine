"""Generate deterministic, player-controlled 60 Hz movement. Verify in a real session before recording."""
import math
from pathlib import Path
import argparse
from PrepareArt import digest,write_json,run,environment
from VerifyTown import runtime_result


def input_sequence():
    actions=[]
    marks={}
    yaw,pitch=42.,2.
    def move(n,turn=None,tilt=None,forward=0,right=0,interact=False):
        nonlocal yaw,pitch
        # Integrate integer mouse counts. Keep any fractional turn in the target, not the next input.
        count_x=0 if turn is None else round((turn-yaw)/.12)
        count_y=0 if tilt is None else round((pitch-tilt)/.12)
        last_x=last_y=0
        for i in range(1,n+1):
            t=i/n
            weight=.5-.5*math.cos(t*math.pi)
            x,y=round(weight*count_x),round(weight*count_y)
            actions.append([forward,right,x-last_x,y-last_y,interact and i==1])
            last_x,last_y=x,y
        yaw+=.12*count_x
        pitch-=.12*count_y
    def chapter(label):marks[label]=len(actions)+1
    chapter('forecourt')
    move(54,30.,7.)
    move(71,90.,-3.)
    move(118,forward=1)
    chapter('crossing')
    move(94,0.,-4.)
    move(121,forward=1)
    chapter('look')
    move(83,68.,9.)
    move(97,90.,1.4)
    move(107,90.,-1.4)
    move(86,90.,3.8)
    chapter('brake')
    move(94,90.,12.)
    move(92,0.,-1.8)
    move(110,forward=1)
    chapter('sidewalk')
    move(113,-90.,-3.)
    move(37,forward=1)
    move(11,forward=1,right=1)
    move(158,forward=1)
    chapter('coupe')
    move(95,-192.,-12.)
    move(69,-210.,-10.)
    chapter('door')
    move(135,-360.,-3.)
    move(25,interact=True)
    move(62,forward=1)
    chapter('bakery')
    move(92,-428.,-11.)
    move(107,-309.,-8.)
    move(68,-289.,-3.)
    return dict(version=1,simulationHz=60,frames=actions),marks


def play(stage,work,backend,limit=None):
    keys,times=input_sequence()
    if limit:keys['frames']=keys['frames'][:limit]
    n=len(keys['frames'])
    work.mkdir(parents=True,exist_ok=False)
    write_json(work/'actions.json',keys)
    write_json(work/'settings.json',dict(volume=0,version=1))
    args=[stage/'AntRuntime.exe','--rhi='+backend,'--frames='+str(n),'--render-hz=60','--render-hidden',
      '--replay='+str(work/'actions.json'),'--save='+str(work/'slot.json'),'--log='+str(work/'engine.log'),
      '--resolution=1920x1080','--wait-regions']
    if backend=='null':args+=['--vg=off','--vt=off','--vsm=off','--gi=off']
    else:args+=['--frame-times='+str(work/'times.csv'),'--pace-render']
    run(args,work/'console.log',work,environment(work))
    r=runtime_result(work/'console.log')
    game=r['gameplay']
    assert r['success']and game['replayFinished']and game['fixedSteps']==n and not r['additiveRegions']['failures']
    events=[v for v in game['events'] if v['name'].startswith('Rail') or v['name']=='SwingDoor']
    print(n,game['position'],game['yaw'],game['pitch'],[(v['name'],v['step'])for v in events],flush=True)
    if not limit:
        assert all(any(e['name']==k for e in events)for k in ('RailYield','RailClear','SwingDoor'))
        x,y,z=game['position']
        assert .8<x<2.1 and abs(y+.44)<.42 and abs(z)<.1
        write_json(work/'receipt.json',dict(stage=digest(stage/'Manifest.json'),events=events,position=game['position'],
                    steps=n,actions=digest(work/'actions.json'),chapters=times))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stage',required=True,type=Path)
    p.add_argument('--work',required=True,type=Path)
    p.add_argument('--backend',choices=['d3d12','null'],default='null')
    p.add_argument('--limit',type=int)
    a=p.parse_args()
    play(a.stage.resolve(),a.work.resolve(),a.backend,a.limit)

