"""Camera cuts, object motion, native hidden window resize and temporal convergence."""
import argparse
import json
import tempfile
from pathlib import Path

import numpy as np

from PrepareArt import digest, environment, run, write_json
from SourceArt.NativeResolution.Capture import CAMERAS
from TownLayout import route_key
from VerifyTown import path_for, ppm, runtime_result


def require(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def execute(stage, work, route, captures, settings, args):
    work.mkdir(exist_ok=False)
    write_json(work/'route.json', route)
    write_json(work/'quality.json',dict(Version=1,**settings))
    write_json(work/'settings.json',dict(version=1,volume=0))
    frames = route['Keys'][-1]['Frame']
    cmd = [stage/'AntRuntime.exe','--render-hidden','--rhi=d3d12','--wait-regions','--render-hz=60',
           '--photo-mode','--resolution=1920x1080','--rhi-validation=required',f'--frames={frames}',
           '--render-overrides='+str(work/'quality.json'),'--region-route='+str(work/'route.json'),
           '--timings='+str(work/'timings.json'),'--save='+str(work/'save.json'),'--log='+str(work/'player.log'),
           '--frame-capture='+str(work/'town.ppm'),'--capture-frames='+','.join(str(x) for x in sorted(captures)),
           *args]
    run(cmd,work/'console.log',work,environment(work))
    data = json.loads((work/'timings.json').read_bytes())
    rows = data['renderFeatures']['frames']
    result = runtime_result(work/'console.log')
    require(data['success'] and result['success'] and result['presented']==frames and len(rows)==frames and
            not data['droppedAdditiveRegionChanges'] and
            not any(r['virtualResources']['streamFailedPages'] for r in rows),'Incomplete hidden player run')
    return data


def resize(stage, work):
    v = CAMERAS['arrival']
    total=210
    route = dict(Version=1,Keys=[dict(route_key(i,v['eye'],v['target']),FovY=v['fovy']) for i in (1,total)])
    expected={52:(1920,1080),116:(1280,720),184:(1920,1080),total:(1920,1080)}
    data = execute(stage,work,route,expected,{},['--resize-at=64:1280x720,133:1920x1080'])
    require(data['resize']['applied']>=2, 'Missing native resize')
    rows = data['renderFeatures']['frames']
    cuts = [r['frame'] for r in rows if not r['temporal']['validHistory']]
    for frame in (64,133):
        require(any(frame<=n<=frame+3 for n in cuts),f'Stale history across resize at {frame}')
    for n,extent in expected.items():
        width,height,pixels=ppm(path_for(work,n,total))
        require((width,height)==extent and len(set(pixels[::61]))>30 and rows[n-1]['temporal']['validHistory'],
                f'Frame {n} was not rebuilt at {extent}')
    return dict(resize=data['resize'],invalidFrames=cuts,checks=expected)


def sequence(stage, root):
    views=['arrival','inside','blades','cinema']
    route=dict(Version=1,Keys=[])
    frames=[]
    for i, name in enumerate(views):
        v=CAMERAS[name]
        offset=i*96
        for frame,delta in [(1,0),(48,0),(60,.16),(96,.16)]:
            eye,target=list(v['eye']),list(v['target'])
            eye[0]+=delta
            target[0]+=delta
            route['Keys'].append(dict(route_key(offset+frame,eye,target),FovY=v['fovy']))
        frames.extend(offset+f for f in [*range(41,61),61,62,64,68,76,92,94,96])
    total=frames[-1]
    modes={}
    # Raw ppm files from these two bounded runs live only while measuring them.
    with tempfile.TemporaryDirectory(prefix='pairs-',dir=root) as tmp:
        for mode in ('temporal','spatial'):
            work=Path(tmp)/mode
            timeline=execute(stage,work,route,frames,dict(TemporalAA=mode=='temporal'),['--aa=spatial'])
            history=[r['temporal'] for r in timeline['renderFeatures']['frames']]
            cuts=[i for i,r in enumerate(history,1) if not r['validHistory']]
            if mode=='temporal':
                for i in range(len(views)):
                    require(not history[i*96]['validHistory'] and history[i*96+2]['validHistory'],
                            f'Unexpected camera history for {views[i]}')
                require(max(r['motionSkinnedSections'] for r in history)>0 and
                        max(r['motionWindSections'] for r in history)>0, 'Missing animated geometry')
            require(all(r['enabled']==(mode=='temporal') for r in history),'AA mode did not apply')
            keep=root/mode
            keep.mkdir()
            for name in ('route.json','timings.json','quality.json','player.log'):
                (keep/name).write_bytes((work/name).read_bytes())
            modes[mode]=dict(invalidFrames=cuts,peakSkin=max(r['motionSkinnedSections'] for r in history),
                             peakWind=max(r['motionWindSections'] for r in history),
                             meanGpuMs=timeline['overall']['metrics']['gpuFrame']['meanMs'])

        def luma(mode,frame):
            w,h,data=ppm(path_for(Path(tmp)/mode,frame,total))
            require((w,h)==(1920,1080),'Capture size changed')
            rgb=np.frombuffer(data,np.uint8).reshape(h,w,3)
            return rgb[:,:,0]*np.float32(.2126)+rgb[:,:,1]*np.float32(.7152)+rgb[:,:,2]*np.float32(.0722)

        results={}
        for i,name in enumerate(views):
            start=i*96
            # Ignore moving characters and wind at the stopping point. The reference is the
            # late temporal mean, so this measures convergence, not error against ground truth.
            stops=(61,62,64,68,76)
            reference=np.mean([luma('temporal',start+f) for f in (92,94,96)],axis=0)
            mask=np.ptp([luma('spatial',start+f) for f in (*stops,92,94,96)],axis=0)<2
            require(mask.mean()>.1,'Too few static pixels for the hold')
            row=dict(staticFraction=float(mask.mean()))
            for mode in modes:
                moving=[]
                held=[]
                prior=None
                for f in range(41,61):
                    image=luma(mode,start+f)
                    if prior is not None:
                        (held if f<=48 else moving).append(float(np.mean(np.abs(prior-image))))
                    prior=image
                row[mode]=dict(heldMean=float(np.mean(held)),movingMean=float(np.mean(moving)),
                               residual={str(f-60):float(np.mean(np.abs(luma(mode,start+f)-reference)[mask]))
                                         for f in stops})
            results[name]=row
    return dict(cameras=results,modes=modes,shiftMeters=.16,simulationHz=60)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--work',type=Path,required=True)
    opts=parser.parse_args()
    stage=opts.stage.resolve(strict=True)
    root=opts.work.resolve()
    root.mkdir(exist_ok=False,parents=True)
    doc=dict(manifest=digest(stage/'Manifest.json'),hidden=True,validation=True)
    doc['window']=resize(stage,root/'window')
    write_json(root/'verification.json',doc)
    print('Resize',doc['window']['invalidFrames'],flush=True)
    doc['motion']=sequence(stage,root)
    write_json(root/'verification.json',doc)
    print('Measured',list(doc['motion']['cameras']))
