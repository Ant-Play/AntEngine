"""M42 same-camera measurements in the installed D3D12 player. Use a new work directory."""
import argparse
from collections import defaultdict
import math
from pathlib import Path
from statistics import mean

import numpy as np

from PrepareArt import digest, environment, run, write_json
from TownLayout import route_key
from VerifyFoliage import VIEWS
from VerifyPhysics import Bay, read, require
from VerifyTown import path_for, ppm, runtime_result, save_png


# Blender axes, in metres. For the first and last stop only the simulation clock changes.
CAMERAS = dict(sidewalk=VIEWS['sidewalk'],
    planter=((9.41,-1.56,1.31),(10.24,-.38,.68)),
    entry=VIEWS['entry'], oak=VIEWS['oak'],
    garden=((26.86,24.94,2.48),(24.66,23.82,2.07)),
    willow=((31.44,29.74,3.81),(32.82,32.53,4.52)),
    edge=((28.05,43.22,5.18),(22.54,46.04,5.18)),
    distant=((36.73,40.96,6.28),(22.54,46.04,5.18)),
    roof=VIEWS['roof'], back=VIEWS['sidewalk'])
LENGTH = 60


def track():
    keys = []
    for i, view in enumerate(CAMERAS.values()):
        for n in (1,LENGTH):
            keys.append(dict(route_key(i*LENGTH+n,*view), FovY=56))
    return dict(Version=1, Keys=keys)


def take(stage, work, mode, view):
    work.mkdir(parents=True, exist_ok=False)
    wind = mode=='wind'
    preset = read(stage/'Game/rendering.json')
    preset['FoliageWind'] = .033 if wind else 0.
    if mode=='detail':
        preset['FoliageDetailCulling'] = False
    write_json(work/'quality.json', preset)
    write_json(work/'route.json', track())
    write_json(work/'settings.json', dict(version=1,volume=0))
    total = LENGTH*len(CAMERAS)
    command = [stage/'AntRuntime.exe','--rhi=d3d12','--render-hidden','--resolution=1920x1080',
               '--photo-mode','--render-hz=60','--wait-regions','--lighting-preset=afternoon',f'--frames={total}',
               '--timings='+str(work/'timing.json'),'--region-route='+str(work/'route.json'),
               '--render-overrides='+str(work/'quality.json'),'--save='+str(work/'slot.json'),
               '--log='+str(work/'player.log')]
    if view!='timed':
        frames = [LENGTH*i for i in range(1,len(CAMERAS)+1)]
        if view=='lit':
            frames = sorted(f-k for f in frames for k in (0,1,2,3))
        else:
            command += ['--lighting-view='+view]
        command += ['--frame-capture='+str(work/'town.ppm'),'--capture-frames='+','.join(map(str,frames))]
    run(command, work/'console.log', work, environment(work))
    return analyze(stage, work, mode, view)


def pixels(work, n):
    width,height,raw=ppm(path_for(work,n,LENGTH*len(CAMERAS)))
    require((width,height)==(1920,1080),'frame size')
    return np.frombuffer(raw,dtype=np.uint8).reshape(height,width,3)


def percentile(seq,q):
    return sorted(seq)[math.ceil(q*len(seq))-1]


def analyze(stage, work, mode, view):
    data=read(work/'timing.json')
    rr=runtime_result(work/'console.log')
    total = LENGTH*len(CAMERAS)
    samples=data['renderFeatures']['frames']
    require(data['success'] and rr['success'] and rr['presented']==total and len(samples)==total and
            not rr['additiveRegions']['failures'] and not data['droppedAdditiveRegionChanges'] and
            all(f['virtualResources']['streamFailedPages']==0 for f in samples),'incomplete or failed streaming')
    require(all(f['vsm']['renderedPages']<=f['vsm']['updateBudget'] for f in samples),'VSM budget exceeded')
    if view in ('lit','timed'):
        require(all(data['renderFeatures'][k] for k in ('vg','vt','vsm','gi')), 'feature disabled')
        wind=max(f['temporal']['motionWindSections'] for f in samples)
        require((mode=='wind')==(wind>0), 'wind vectors')
    scene=next(a['Id'] for a in read(stage/'Manifest.json')['Assets'] if a['LogicalPath'].endswith('CedarHeights.antscene'))
    changes=[(r['frame'],scene in r['active']) for r in data['additiveRegionChanges']]
    require(any(state for _,state in changes) and not changes[-1][1], 'district did not turn over')
    stats = dict(mode=mode,view=view,manifest=digest(stage/'Manifest.json'),trace=digest(work/'timing.json'),
                 path=digest(work/'route.json'),settings=digest(work/'quality.json'),adapter=data['adapter'],
                 regions=changes,process=data['processMemory'],accepted=data['overall']['acceptedPresents'],
                 frames=total,views={})
    gpu=defaultdict(lambda:defaultdict(float))
    for e in read(work/'timing.json.gpu.trace.json')['traceEvents']:
        if 'dur' in e:
            gpu[e['args']['frame']][e['name']]+=e['dur']/1000
    wall=data['submissionClock']['returnWallMs']
    require(len(wall)==total and len(gpu)>total*.98, 'missing GPU or submission timeline')
    intervals = [0]+[b-a for a,b in zip(wall,wall[1:])]
    residency=[]
    for i, name in enumerate(CAMERAS):
        start, end=i*LENGTH,(i+1)*LENGTH
        shot=samples[start:end]
        steady=shot[24:]
        stamp=[gpu[f['frame']] for f in steady if 'Frame' in gpu[f['frame']]]
        require(len(stamp)>=len(steady)-3, 'GPU correlation')
        times=intervals[start+24:end]
        slow=max(range(max(1,start),end),key=intervals.__getitem__)
        cuts = dict(gpuMs=mean(t['Frame'] for t in stamp),gpuP95=percentile([t['Frame'] for t in stamp],.95),
                    gpuP99=percentile([t['Frame'] for t in stamp],.99),
                    baseMs=mean(t['SwapChainSceneBasePass'] for t in stamp),
                    shadowMs=mean(t['VirtualShadow.RenderPages'] for t in stamp),
                    submitMs=mean(times),submitP95=percentile(times,.95),submitP99=percentile(times,.99),
                    worstMs=intervals[slow],worstFrame=slow+1,peakDXGiMiB=max(f['dxgiLocalBytes'] for f in shot)/1048576,
                    draws=mean(f['surfaceDrawCalls'] for f in steady),
                    triangles=mean(f['nonVirtualSurfaceTriangles'] for f in steady),
                    vsmPages=sum(f['vsm']['renderedPages'] for f in shot),
                    vsmWind=max(f['vsm']['windCasters'] for f in shot),
                    windSections=max(f['temporal']['motionWindSections'] for f in shot),
                    vtMissEnd=shot[-1]['virtualResources']['textureMissingPages'],
                    vtMissPeak=max(f['virtualResources']['textureMissingPages'] for f in shot),
                    vtResident=shot[-1]['virtualResources']['textureResidentPages'],
                    vtUpload=sum(f['virtualResources']['textureUploadedBytes'] for f in shot),
                    geometryFallback=shot[-1]['virtualResources']['geometryFallbackClusters'])
        if 'foliage' in shot[-1]:
            cuts['foliage']=shot[-1]['foliage']
            residency.append(cuts['foliage']['resident'])
        if view!='timed':
            img=pixels(work,end)
            if view=='lit':
                save_png(work/(name+'.png'),1920,1080,img.tobytes())
                cuts['image']=digest(work/(name+'.png'))
                residual=[np.abs(pixels(work,n).astype(np.int16)-pixels(work,n+1)).mean() for n in range(end-3,end)]
                cuts['lateFrameMAE']=float(mean(residual))
            elif view=='foliage':
                cuts['visibleFraction']=float((img[:,:,0]>127).mean())
            elif view=='foliage-overdraw':
                counts=img[:,:,0].astype(np.int32)
                cuts.update(fragments=int(counts.sum()), overdraw=float(counts.mean()),
                            saturated=int((counts==255).sum()), maxLayers=int(counts.max()))
        stats['views'][name]=cuts
    if residency:
        require(residency[0]==residency[-1] and max(residency)>residency[0], 'residency not restored')
        if mode=='detail':
            require(not any(row['foliage']['distanceCulled'] for row in stats['views'].values()),'detail control')
        elif mode!='tagged':
            require(max(row['foliage']['distanceCulled'] for row in stats['views'].values())>0, 'no LOD transitions')
    if view=='foliage':
        require(0<max(row['visibleFraction'] for row in stats['views'].values())<1, 'blank mask')
    if view=='foliage-overdraw':
        require(max(row['maxLayers'] for row in stats['views'].values())>3, 'fragment counter is not additive')
    write_json(work/'result.json',stats)
    print(mode,view,round(mean(d['gpuMs'] for d in stats['views'].values()),3),residency,flush=True)
    return stats


def compare(root):
    def case(mode,view):
        return root/(mode+'-'+view)
    result=dict(version=1, runs={}, differences={})
    for mode in ('base','tagged','calm','wind','detail'):
        views=['lit','timed'] if mode in ('base','detail') else ['lit','timed','foliage','foliage-overdraw']
        runs=result['runs'][mode]={v:read(case(mode,v)/'result.json') for v in views}
        if mode in ('base','detail'):
            continue
        for name in CAMERAS:
            mask=runs['foliage']['views'][name]
            shaded=runs['foliage-overdraw']['views'][name]
            require(shaded['overdraw']+.001>=mask['visibleFraction'],'coverage exceeds shaded samples')
            shaded['fragmentsPerVisiblePixel']=shaded['overdraw']/max(mask['visibleFraction'],1/2073600)
    require(len({r['path'] for runs in result['runs'].values() for r in runs.values()})==1,'different route')
    for left,right in [('base','tagged'),('base','calm'),('calm','wind'),('calm','detail')]:
        reports=result['differences'][left+'-'+right]={}
        for i,name in enumerate(CAMERAS):
            n=(i+1)*LENGTH
            delta=np.abs(pixels(case(left,'lit'),n).astype(np.int16)-pixels(case(right,'lit'),n))
            reports[name]=dict(mae=float(delta.mean()),p99=float(np.percentile(delta,99)),
                               fractionOver8=float((delta.max(axis=2)>8).mean()))
    # Fixed 1080p sample rectangles at the willow. This measures image change, including lighting.
    n=(list(CAMERAS).index('willow')+1)*LENGTH
    a,b=(pixels(case(k,'lit'),n) for k in ('wind','calm'))
    x,y=(pixels(case(k,'foliage'),n)[:,:,0]>127 for k in ('wind','calm'))
    result['willow']={}
    for name,box in [('trunk',[935,918,1002,1035]),('sprays',[300,80,804,508]),('crown',[1140,165,1660,509])]:
        x0,y0,x1,y1=box
        region=(slice(y0,y1),slice(x0,x1))
        result['willow'][name]=dict(rect=box,mean=float(np.abs(a[region].astype(np.int16)-b[region]).mean()),
            changedMask=float((x[region]!=y[region]).mean()),coverage=float(x[region].mean()))
    write_json(root/'comparison.json',result)
    return result


def settle(stage, work):
    """Hold the return framing for over five seconds to distinguish missing and failed pages."""
    work.mkdir(parents=True,exist_ok=False)
    keys=[dict(route_key(n,*CAMERAS[v]),FovY=56) for n,v in
          [(1,'sidewalk'),(132,'sidewalk'),(133,'roof'),(288,'roof'),(289,'back'),(600,'back')]]
    write_json(work/'route.json',dict(Version=1,Keys=keys))
    write_json(work/'settings.json',dict(version=1,volume=0))
    run([stage/'AntRuntime.exe','--rhi=d3d12','--rhi-validation=required','--render-hidden',
         '--wait-regions','--render-hz=60','--frames=600','--photo-mode','--resolution=1920x1080',
         '--lighting-preset=afternoon','--region-route='+str(work/'route.json'),
         '--log='+str(work/'player.log'),'--save='+str(work/'slot.json'),'--timings='+str(work/'timing.json')],
        work/'console.log',work,environment(work))
    timeline=read(work/'timing.json')
    rows=timeline['renderFeatures']['frames']
    require(timeline['success'] and len(rows)==600 and timeline['mode']['validation'] and
            all(r['virtualResources']['streamFailedPages']==0 for r in rows),'streaming test failed')
    require(rows[131]['foliage']['resident']==rows[-1]['foliage']['resident']<rows[287]['foliage']['resident'],
            'hill failed to stream out')
    missing=[r['virtualResources']['textureMissingPages'] for r in rows[288:]]
    result=dict(manifest=digest(stage/'Manifest.json'),trace=digest(work/'timing.json'),firstFrame=289,
        missed=missing,peak=max(missing),zeroInLast60=missing[-60:].count(0),peakInLast60=max(missing[-60:]),
        requests=sum(r['virtualResources']['textureFeedbackPages'] for r in rows[-60:]),
        uploadedBytes=sum(r['virtualResources']['textureUploadedBytes'] for r in rows[288:]),
        resident=[rows[n-1]['foliage']['resident'] for n in (132,288,600)],
        lastResidentPages=rows[-1]['virtualResources']['textureResidentPages'],
        capacity=read(stage/'Game/rendering.json')['TexturePages'])
    write_json(work/'recovery.json',result)
    print('VT on return',result['peak'],result['zeroInLast60'],result['peakInLast60'],result['lastResidentPages'])
    return result


def transitions(stage, work):
    # Compare the moving LOD policy to the very same camera with all detail layers.
    # We only read back the moving section, in a disposable area owned by this test.
    from tempfile import TemporaryDirectory
    work.mkdir(parents=True,exist_ok=False)
    keys=[dict(route_key(f,*CAMERAS[k]),FovY=56) for f,k in
          [(1,'distant'),(48,'distant'),(144,'edge'),(192,'edge'),(288,'distant'),(342,'distant')]]
    frames=list(range(48,145))+[160,176,192,216,240,264,288,326,334,342]
    write_json(work/'route.json',dict(Version=1,Keys=keys))
    write_json(work/'settings.json',dict(version=1,volume=0))
    policy=read(stage/'Game/rendering.json')
    proof=dict(manifest=digest(stage/'Manifest.json'),path=digest(work/'route.json'),variants={})
    with TemporaryDirectory(prefix='lod-',dir=work) as tmp:
        folders={}
        for mode in ('calm','detail','wind'):
            folder=folders[mode]=Path(tmp)/mode
            folder.mkdir()
            settings=dict(policy,FoliageWind=.033 if mode=='wind' else 0.,FoliageDetailCulling=mode!='detail')
            write_json(work/(mode+'.json'),settings)
            output=work/(mode+'-timing.json')
            command=[stage/'AntRuntime.exe','--rhi=d3d12','--render-hidden','--render-hz=60',
                '--wait-regions','--frames=342','--resolution=1280x720','--photo-mode','--lighting-preset=afternoon',
                '--region-route='+str(work/'route.json'),'--render-overrides='+str(work/(mode+'.json')),
                '--timings='+str(output),'--save='+str(work/'slot.json'),'--log='+str(work/(mode+'.log')),
                '--frame-capture='+str(folder/'town.ppm'),'--capture-frames='+','.join(map(str,frames))]
            run(command,work/(mode+'-console.log'),work,environment(work))
            data=read(output)
            rows=data['renderFeatures']['frames']
            require(data['success'] and len(rows)==342 and not any(
                r['virtualResources']['streamFailedPages'] for r in rows),'missing LOD frames')
            count=[r['foliage']['distanceCulled'] for r in rows]
            if mode=='detail':
                require(not any(count),'full detail still removed instances')
            else:
                require(min(count)<max(count),'no distance tier change')
            proof['variants'][mode]=dict(trace=digest(output),minimumCulled=min(count),maximumCulled=max(count),
                start=rows[47]['foliage'],near=rows[143]['foliage'],returning=rows[-1]['foliage'],
                vtMissing=[rows[n-1]['virtualResources']['textureMissingPages'] for n in (48,192,342)],
                vsmPages=sum(r['vsm']['renderedPages'] for r in rows),
                windMotion=max(r['temporal']['motionWindSections'] for r in rows))
        def rgb(mode,n):
            w,h,f=ppm(path_for(folders[mode],n,342))
            require((w,h)==(1280,720),'wrong motion frame size')
            return np.frombuffer(f,dtype=np.uint8).astype(np.int16).reshape(h,w,3)
        residual=[]
        for n in range(48,145):
            delta=rgb('calm',n)-rgb('detail',n)
            if n>48:
                change=np.abs(delta-last)
                residual.append(dict(frame=n,mean=float(change.mean()),over16=float((change.max(axis=2)>16).mean())))
            last=delta
        proof['motion']=dict(meanExcess=float(mean(r['mean'] for r in residual)),
            largestChange=max(residual,key=lambda x:x['mean']),largestArea=max(residual,key=lambda x:x['over16']))
        for mode,rec in proof['variants'].items():
            rec['stationaryMAE']=float(np.abs(rgb(mode,334)-rgb(mode,342)).mean())
            rec['returnMAE']=float(np.abs(rgb(mode,48)-rgb(mode,342)).mean())
    write_json(work/'transitions.json',proof)
    print(proof['motion'],flush=True)
    return proof


def walk(stage, work, mode):
    bay = Bay(stage, work, True)
    points = read(stage/'Game/Tours/MainWalk.json')['Waypoints']
    policy = read(stage/'Game/rendering.json')
    policy['FoliageWind'] = .033 if mode=='wind' else 0.
    write_json(work/'settings-render.json',policy)
    def launch(name, resume=None, **kwargs):
        return bay.player(name,resume,extra=['--render-overrides='+str(work/'settings-render.json'),
            '--timings='+str(work/name/'timing.json')],**kwargs)
    state = launch('town',points=points)
    actual = read(work/'town/walk.json')['waypoints']
    require(all(r['grounded'] and r['passed'] for r in actual),'walk failed or lost footing')
    def stream(name):
        record=read(work/name/'timing.json')
        require(record['success'] and not record['droppedAdditiveRegionChanges'],'incomplete region data')
        frames=record['renderFeatures']['frames']
        require(not any(r['virtualResources']['streamFailedPages'] for r in frames),'stream failure')
        membership=[r['foliage']['resident'] for r in frames if 'foliage' in r]
        values=dict(trace=digest(work/name/'timing.json'),regions=len(record['additiveRegionChanges']),
                    instances=sorted(set(membership)),peakLocalMiB=max(r['dxgiLocalBytes'] for r in frames)/1048576,
                    shadowPages=max(r['vsm']['renderedPages'] for r in frames),
                    wind=max(r['temporal']['foliageWindMeters'] for r in frames))
        if membership:
            values.update(first=membership[0],last=membership[-1])
        return values
    result=dict(manifest=bay.manifest,mode=mode,tour=digest(stage/'Game/Tours/MainWalk.json'),
                steps=state['fixedSteps'],inputs=digest(work/'town/record.json'),stream=stream('town'),
                waypoints=len(actual),markers=state['animation']['markers'],position=state['position'],
                actors=[r['interactionActor'] for r in actual if r['interactPressed']])
    write_json(work/'walk-proof.json',result)
    if mode=='wind':
        saved=read(work/'town/save.json')
        index=next(i for i,x in enumerate(points) if x['Name']=='Sign lookout register')
        stop=launch('hill',saved,frames=90)
        back=launch('return',saved,points=points[index+1:])
        require(stop['restored'] and back['restored'] and not any(b['resident'] for b in stop['physics']['bodies'])
                and all(b['resident'] for b in back['physics']['bodies']), 'region bodies not restored')
        summary=stream('return')
        arrival=stream('hill')
        require(arrival['last']==max(result['stream']['instances']) and
                summary['last']==result['stream']['first']<arrival['last'],'plant residency not restored')
        result.update(checkpoint=arrival,returning=summary,returnSteps=back['fixedSteps'])
        write_json(work/'walk-proof.json',result)
    print('Walking route',mode,result['steps'],result['stream'],flush=True)
    return result


def compare_walk(root):
    modes=['base','calm','wind']
    data={v:read(root/('walk-'+v)/'walk-proof.json') for v in modes}
    base=data['base']
    for rec in data.values():
        require(all(rec[k]==base[k] for k in ('steps','markers','position','tour','actors','waypoints','inputs')),
                'character route, interaction or marker schedule changed')
    write_json(root/'walk-comparison.json',data)
    return data


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    for field in ('base','tagged','stage','work'):
        ap.add_argument('--'+field,type=Path,required=True)
    opts=ap.parse_args()
    root=opts.work.resolve()
    for version in ('base','tagged','calm','wind','detail'):
        stage={'base':opts.base,'tagged':opts.tagged}.get(version,opts.stage).resolve(strict=True)
        for kind in ('lit','timed','foliage','foliage-overdraw'):
            if kind.startswith('foliage') and version in ('detail','base'):
                continue
            take(stage,root/(version+'-'+kind),version,kind)
    compare(root)
    for mode in ('base','calm','wind'):
        walk((opts.base if mode=='base' else opts.stage).resolve(),root/('walk-'+mode),mode)
    compare_walk(root)
    transitions(opts.stage.resolve(),root/'transitions')
    settle(opts.stage.resolve(),root/'recovery')
