"""Measure the same held views and low-speed dolly in two packaged versions."""
import argparse
import json
from pathlib import Path
import sys

HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE.parents[1]))
from SourceArt.Promenade.Capture import cameras, route_key, runtime_result
from VerifyTemporal import measure
from PrepareArt import digest, write_json, run, environment

VIEWS=[
    ('remedy',{'bottles':[196,164,856,735],'glass':[1010,237,1529,787]}),
    ('bake',{'window':[84,245,431,590],'door':[676,236,1132,662]}),
    ('cinema',{'lamps':[550,228,1280,431],'wall':[1330,312,1540,843]})]


def inspect(stage,work,height=1080):
    width = {1080:1920, 1440:2560, 2160:3840}[height]
    # Reproject region boundaries only. Images remain at native resolution.
    regions = {key: {name: [round(v*height/1080) for v in rect] for name,rect in boxes.items()}
               for key,boxes in VIEWS}
    work.mkdir(exist_ok=False,parents=True)
    keys=[]
    slices={}
    for n,key in enumerate(regions):
        v=cameras[key]
        first=n*143
        # Hold until both texture pages and history have settled, then move
        # the eye and the target together by 64 mm over 16 render samples.
        for local,shift in ((1,0),(121,0),(137,.064),(143,.064)):
            eye=v['eye'].copy()
            target=v['target'].copy()
            eye[0]+=shift
            target[0]+=shift
            keys.append(dict(route_key(first+local,eye,target),FovY=v['fovy']))
        slices[key]={'hold':list(range(first+111,first+122)),'dolly':list(range(first+121,first+138))}
    total=keys[-1]['Frame']
    frames=sorted({i for x in slices.values() for seq in x.values() for i in seq}|{total})
    route=work/'camera.json'
    write_json(route,dict(Version=1,Keys=keys))
    write_json(work/'settings.json',dict(version=1,volume=0))
    args=[stage/'AntRuntime.exe','--rhi=d3d12','--render-hidden','--wait-regions','--photo-mode',
          f'--resolution={width}x{height}','--render-hz=60','--pace-render',f'--frames={total}',
          '--lighting-preset=afternoon','--region-route='+str(route),'--timings='+str(work/'timing.json'),
          '--save='+str(work/'slot.json'),'--log='+str(work/'game.log'),
          '--frame-capture='+str(work/'town.ppm'),'--capture-frames='+','.join(map(str,frames))]
    run(args,work/'log.txt',work,environment(work))
    state=runtime_result(work/'log.txt')
    if not state['success'] or state['presented']!=total:raise ValueError('Incomplete sequence')
    timing=json.loads((work/'timing.json').read_bytes())
    if not timing['success'] or timing['droppedAdditiveRegionChanges']:raise ValueError('Incomplete region changes')
    if any(row['virtualResources']['streamFailedPages'] for row in timing['renderFeatures']['frames']):
        raise ValueError('Unresolved streaming failures')
    results={}
    for key,boxes in regions.items():
        results[key]={label:measure(work,seq,boxes,total,resolution=(width,height))
                      for label,seq in slices[key].items()}
    record=dict(package=digest(stage/'Manifest.json'),camera=digest(route),submitted=total,captured=len(frames),
                resolution=[width,height],boxes=regions,measurements=results)
    write_json(work/'continuity.json',record)
    print(work.name, {k:round(v['meanAbs8bit'],3) for data in results.values() for k,v in data['hold'].items()})


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work',type=Path,required=True)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--height',type=int,choices=(1080,1440,2160),default=1080)
    args=parser.parse_args()
    inspect(args.stage.resolve(strict=True),args.work.resolve(),args.height)
