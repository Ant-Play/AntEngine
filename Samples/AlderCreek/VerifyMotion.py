"""Verify split skeletal assets, contact timing, pose budgets and the live rig overlay."""
import argparse
import json
import math
from pathlib import Path

from PrepareArt import SAMPLE, digest, run, write_json, environment
from SourceArt.Motion.Extract import extract, town
from TownLayout import route_key
from TownRoutes import VIEWPOINTS
from VerifyPhysics import Bay, read, require
from VerifyTown import path_for, ppm, save_png


def check_assets(work, tools):
    source=work/'reimport'
    stats=town(SAMPLE,source)
    for path in source.iterdir():
        require(digest(path)==digest(SAMPLE/'Game/Motion'/path.name), 'unstable motion output '+path.name)
    other=SAMPLE.parent/'RepairStation'
    machine=next((other/'Content').rglob('T-07*.antmesh'))
    external=work/'external/Game'
    (external/'Motion').mkdir(parents=True)
    stats['T07']=extract(machine,'asset://Game/'+machine.relative_to(other/'Content').as_posix(),
                         external/'Motion','T07')
    log=work/'proof.log'
    run([tools/'tests/AntMotionProof.exe',SAMPLE.parents[1],external],log,work,environment(work))
    lines=log.read_text(encoding='utf-8-sig').splitlines()
    rigs=[json.loads(line.split(' ',1)[1]) for line in lines if line.startswith('MotionProof ')]
    require(len(rigs)==6 and min(r['joints'] for r in rigs)==11,'missing CPU / GPU rig comparison')
    controller=next(json.loads(line.split(' ',1)[1]) for line in lines if line.startswith('MotionControl '))
    return dict(sources=stats,readbacks=rigs,controller=controller)


def view(stage, work):
    bay=Bay(stage,work,True)
    keys=[]
    for i,who in enumerate(('nora','june','tess','overlook','nora')):
        eye,at=VIEWPOINTS[who]
        for frame in (i*120+1,(i+1)*120):
            keys.append(dict(route_key(frame,eye,at),FovY=58))
    route=work/'camera.json'
    write_json(route,dict(Version=1,Keys=keys))
    directory=work/'poses'
    frames=[90,185,330,445,590]
    state=bay.player('poses',None,frames=600,extra=['--animation-debug','--photo-mode','--region-route='+str(route),
        '--timings='+str(directory/'timing.json'),'--frame-capture='+str(directory/'town.ppm'),
        '--capture-frames='+','.join(map(str,frames))])
    stats=state['animation']
    require(stats['activeSkins']>=3 and stats['samples']>0 and stats['skipped']>0, 'missing skin update tiers')
    require(stats['feetAdjusted']>0 and stats['maxCorrectionMeters']<.10, 'foot contacts not exercised')
    data=read(directory/'timing.json')
    require(not data['droppedAdditiveRegionChanges'] and data['success'], 'region recording incomplete')
    shots={}
    for n in frames:
        f=path_for(directory,n,600)
        w,h,rgb=ppm(f)
        require((w,h)==(1920,1080) and len(set(rgb[::117]))>=20,'unusable pose capture')
        target=directory/f'pose-{n}.png'
        save_png(target,w,h,rgb)
        shots[n]=digest(target)
    return dict(animation=stats,shots=shots,regionChanges=len(data['additiveRegionChanges']),
                peakSkinnedSections=max(f['temporal']['motionSkinnedSections'] for f in data['renderFeatures']['frames']))


def playback(stage, work):
    bay=Bay(stage,work)
    points=read(stage/'Game/Tours/MainWalk.json')['Waypoints']
    first=bay.player('tour',None,points=points)
    saved=read(work/'tour/save.json')
    require(saved['version']>=6 and len(saved['motions'])>=3,'motion snapshot did not survive region exit')
    index=next(i for i,x in enumerate(points) if x['Name']=='Sign lookout register')
    resumed=bay.player('return',saved,points=points[index+1:])
    require(resumed['animation']['resumed']>0 and resumed['restored'],'motion did not resume from the lookout')
    def markers(game):
        return [(e['step'],e['subject'],e['value']) for e in game['events'] if e['name']=='MotionMarker']
    events=markers(first)
    require(events and len(events)==len(set(events)),'missing or duplicated marker')
    tests={}
    for hz in (30,120):
        other=bay.player('replay-'+str(hz),None,replay=work/'tour/record.json',hz=hz)
        require(other['replayFinished'] and other['fixedSteps']==first['fixedSteps'],'different replay horizon')
        comparison=markers(other)
        require(events==comparison and math.dist(other['position'],first['position'])<1e-5,
                f'{hz} Hz changed a contact event or player position')
        tests[hz]=dict(markers=len(comparison),sameSchedule=events==comparison,
                       endpointMeters=math.dist(other['position'],first['position']))
    return dict(animation=first['animation'],restored=resumed['animation'],recording=digest(work/'tour/record.json'),
                markers=events,comparisons=tests)


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--tools',type=Path,required=True)
    ap.add_argument('--stage',type=Path,required=True)
    ap.add_argument('--work',type=Path,required=True)
    ap.add_argument('--only',choices=('assets','view','playback'))
    args=ap.parse_args()
    stage=args.stage.resolve(strict=True)
    work=args.work.resolve()
    work.mkdir(exist_ok=False,parents=True)
    summary=dict(manifest=digest(stage/'Manifest.json'))
    for name in ([args.only] if args.only else ['assets','view','playback']):
        summary[name]=check_assets(work,args.tools.resolve()) if name=='assets' else globals()[name](stage,work/name)
        write_json(work/'verification.json',summary)
        print(name,'measured',flush=True)
