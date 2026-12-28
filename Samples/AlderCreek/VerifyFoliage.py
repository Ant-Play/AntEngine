"""Cedar Heights and the street, identical fixed simulation steps for each wind comparison."""
import argparse,json,math
from pathlib import Path
from statistics import mean,median
from PrepareArt import digest,environment,run,write_json
from TownLayout import route_key
from TownRoutes import VIEWPOINTS
from VerifyTown import path_for,ppm,save_png,runtime_result

VIEWS={
    'sidewalk':((7.3,-2.97,1.569),(10.84,-2.106,2.128)),
    'alley':((12.604,11.04,1.678),(6.616,13.048,1.696)),
    'entry':((30.57,14.487,2.615),(27.291,20.011,2.681)),
    'ledge':((32.127,22.704,3.673),(29.087,23.917,2.698)),
    'oak':((28.236,21.352,3.211),(27.26,23.448,2.37)),
    'roots':((17.535,23.4,1.852),(18.783,23.60,1.548)),
    'grass':((31.58,27.706,2.542),(33.361,28.307,2.508)),
    'bank':((36.05,22.628,4.271),(34.032,29.077,3.807)),
    'pine':((40.03,24.721,4.687),(43.59,22.672,3.683)),
    'rise':((39.93,31.705,5.674),(35.928,34.186,4.823)),
    'roof':VIEWPOINTS['overlook'],
    'return':((30.586,19.229,3.245),(30.314,14.607,2.151)),
}


def read(path):return json.loads(path.read_bytes())


def route(capture):
    keys=[];shots={}
    if capture:
        length=135
        for j,(name,view) in enumerate(VIEWS.items()):
            for frame in (j*length+1,(j+1)*length):
                keys.append(dict(route_key(frame,*view),FovY=56))
            shots[name]=frame
        return keys,shots
    for j,t in enumerate([1,91,156,230,300,360,427,503,572,642,708,779,860,935,986]):
        key=['sidewalk','sidewalk','alley','entry','ledge','oak','grass','bank','pine',
            'rise','roof','roof','entry','alley','sidewalk'][j]
        keys.append(dict(route_key(t,*VIEWS[key]),FovY=60))
    return keys,shots


def stats(work):
    r=read(work/'timing.json')
    rows=r['renderFeatures']['frames']
    assert r['success'] and all(f['virtualResources']['streamFailedPages']==0 for f in rows)
    gpu={}
    for event in read(work/'timing.json.gpu.trace.json')['traceEvents']:
        if 'dur' not in event:continue
        slot=gpu.setdefault(event['args']['frame'],{})
        name=event['name']
        slot[name]=slot.get(name,0)+event['dur']/1000
    samples=[rec for k,rec in gpu.items() if k>120 and 'Frame'in rec]
    def measure(label):
        values=sorted(frame.get(label,0)for frame in samples)
        return dict(mean=mean(values),median=median(values),p95=values[math.ceil(.95*len(values))-1],peak=max(values))
    return dict(frames=len(gpu),features=len(rows),regions=sorted(set(r['activeRegions']for r in rows)),
        gpuMs={k:measure(k)for k in ('Frame','LocalShadow.RenderFaces','VirtualShadow.RenderPages',
            'ScreenOcclusion.CameraDepth','SwapChainSceneBasePass','Temporal.ObjectMotion')},
        peakWind=max(r['temporal']['foliageWindMeters']for r in rows),
        windMotion=max(r['temporal']['motionWindSections']for r in rows),
        localWindFaces=sum(r['localShadows'].get('windFaces',0)for r in rows),
        localFaces=sum(r['localShadows']['renderedFaces']for r in rows),
        windVSM=max(r['vsm']['windCasters']for r in rows),
        maxVSM=max(r['vsm']['renderedPages']for r in rows),
        vsmBudget=r['renderFeatures']['shadowUpdatesPerFrame'],
        meanOrdinaryTriangles=mean(r['nonVirtualSurfaceTriangles']for r in rows),
        peakDXGIMiB=max(r['dxgiLocalBytes']for r in rows)/1048576)


def probe(stage,work,mode,preset):
    work.mkdir(parents=True,exist_ok=False)
    keys,shots=route(mode=='views')
    camera=work/'path.json'
    write_json(camera,dict(Version=1,Keys=keys))
    count=keys[-1]['Frame']
    policy=read(stage/'Game/rendering.json')
    if mode=='calm':policy['FoliageWind']=0.
    if mode=='static-lamps':policy['LocalWindShadows']=False
    controls=work/'options.json';write_json(controls,policy)
    command=[stage/'AntRuntime.exe','--rhi=d3d12','--resolution=1920x1080','--frames='+str(count),
        '--render-hidden','--render-hz=60','--photo-mode','--wait-regions','--region-route='+str(camera),
        '--save='+str(work/'player.save.json'),'--log='+str(work/'player.log'),'--timings='+str(work/'timing.json'),
        '--lighting-preset='+preset,'--render-overrides='+str(controls)]
    if shots:
        command.extend(['--frame-capture='+str(work/'town.ppm'),'--capture-frames='+','.join(map(str,shots.values()))])
    run(command,work/'console.log',work,environment(work))
    rr=runtime_result(work/'console.log')
    assert rr['success'] and rr['presented']==count and not rr['additiveRegions']['failures']
    result=stats(work)
    region=next(a['Id']for a in read(stage/'Manifest.json')['Assets']if a['LogicalPath'].endswith('/CedarHeights.antscene'))
    changes=read(work/'timing.json')['additiveRegionChanges']
    assert any(region in r['active']for r in changes)
    result['regionSteps']=[(r['frame'],region in r['active'])for r in changes]
    assert result['maxVSM']<=result['vsmBudget']
    if mode=='calm':
        assert not any(result[k]for k in ('peakWind','windMotion','localWindFaces','windVSM'))
    else:
        assert all(result[k]>0 for k in ('peakWind','windMotion','windVSM'))
        if mode!='static-lamps':assert result['localWindFaces']>0
        else:assert result['localWindFaces']==0
    for key,n in shots.items():
        width,height,rgb=ppm(path_for(work,n,count))
        save_png(work/(key+'.png'),width,height,rgb)
    result.update(package=digest(stage/'Manifest.json'),player=digest(stage/'AntRuntime.exe'),
        trace=digest(work/'timing.json'),camera=digest(camera),config=digest(controls),mode=mode,preset=preset,shots=shots)
    write_json(work/'report.json',result)
    print(mode, result['gpuMs']['Frame'],result['gpuMs']['LocalShadow.RenderFaces'],flush=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--work',type=Path,required=True)
    parser.add_argument('--mode',choices=['calm','breeze','static-lamps','views'],required=True)
    parser.add_argument('--preset',choices=['afternoon','blue-hour'],default='afternoon')
    args=parser.parse_args()
    probe(args.stage.resolve(),args.work.resolve(),args.mode,args.preset)

