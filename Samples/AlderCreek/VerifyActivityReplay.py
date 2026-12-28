"""Replay recorded input without route assistance, compare logical event ticks and player position."""
from pathlib import Path
import argparse,json,math
from PrepareArt import digest,run,environment,write_json
from VerifyTown import runtime_result


def read(p):return json.loads(p.read_bytes())


def events(game):
    # Disk completion is independently timed. The order, interactions and
    # pose transitions must be reproduced on the same fixed simulation steps.
    return [(r['step'],r['subject'],r['name'],r['value'])for r in game['events']if r['name']!='CheckpointSaved']


def replay(stage,root,source,backend,preset,captures=()):
    root.mkdir(parents=True,exist_ok=False)
    original=runtime_result(source/'console.log')
    if not original['success']:raise ValueError('Recording did not complete')
    path=source/'actions.json'
    actions=read(path)
    n=len(actions['frames'])
    assert n==original['gameplay']['fixedSteps'] and actions['simulationHz']==60
    log=root/'console.log';save=root/'slot.json'
    args=[stage/'AntRuntime.exe','--rhi='+backend,'--render-hz=60','--frames='+str(n),'--wait-regions',
        '--replay='+str(path),'--save='+str(save),'--log='+str(root/'player.log'),'--lighting-preset='+preset]
    if backend=='null':
        args.extend(['--gi=off','--vt=off','--vsm=off','--vg=off'])
    else:
        args.extend(['--render-hidden','--resolution=1920x1080','--photo-mode','--timings='+str(root/'timing.json')])
        if captures:
            assert max(captures)<=n and len(captures)<=256
            args.extend(['--frame-capture='+str(root/'town.ppm'),'--capture-frames='+','.join(map(str,captures))])
    run(args,log,root,environment(root))
    rr=runtime_result(log)
    before=original['gameplay'];game=rr['gameplay']
    assert rr['success']and game['replayFinished']and game['fixedSteps']==n and not rr['additiveRegions']['failures']
    assert math.dist(before['position'],game['position'])<1e-6
    assert abs(game['yaw']-before['yaw'])<1e-6 and abs(game['pitch']-before['pitch'])<1e-6
    a,b=events(before),events(game)
    if a!=b:
        delta=next(((l,r) for l,r in zip(a,b) if l!=r),None)
        raise ValueError(('Simulation changed during input replay',delta,len(a),len(b)))
    if (source/'player.save.json').is_file():
        assert read(save)==read(source/'player.save.json'),'Simulated checkpoint payload changed'
    proof=dict(package=digest(stage/'Manifest.json'),exe=digest(stage/'AntRuntime.exe'),input=digest(path),
        recordedWith=read(source/'proof.json')['package'],recordedEvents=len(a),replayedEvents=len(b),
        steps=n,position=game['position'],preset=preset,backend=backend,save=digest(save)if save.exists()else None)
    write_json(root/'receipt.json',proof)
    print(source.name,n,len(a),'events match',flush=True)
    return rr


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for key in ['stage','work']:p.add_argument('--'+key,type=Path,required=True)
    p.add_argument('--source',type=Path,required=True,nargs='+')
    p.add_argument('--backend',default='null',choices=('null','d3d12'))
    p.add_argument('--preset',default='afternoon',choices=('afternoon','blue-hour'))
    args=p.parse_args()
    for item in args.source:
        replay(args.stage.resolve(),args.work.resolve()/item.name,item.resolve(),args.backend,args.preset)

