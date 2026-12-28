"""Render the Promenade camera survey to a fresh directory without opening a window."""
from pathlib import Path
import argparse
import json
import sys

HERE = Path(__file__).resolve().parent
SAMPLE = HERE.parents[1]
sys.path.insert(0,str(SAMPLE))
from TownLayout import route_key
from PrepareArt import digest, run, environment, write_json
from VerifyTown import path_for, runtime_result, save_png, ppm

cameras = json.loads((HERE.parent/'StreetStudy/Cameras.json').read_bytes())['views']
cameras.update(json.loads((HERE/'Views.json').read_bytes()))
DAY = 'arrival diner front bell brass pass counter rearDoor orchard bake window market crown chemist trust cinema hall matinee gutter walk cross parked hardware hotel remedy redwall porch case'.split()
DUSK = 'arrival front brass pass rearDoor bake window market chemist trust cinema hall matinee walk hardware hotel remedy redwall porch case'.split()


def shots(stage,folder,names,preset,hold=56):
    folder.mkdir(exist_ok=False,parents=True)
    key=[]; frames={}
    for i,n in enumerate(names):
        v=cameras[n]
        for j in (1+i*hold,(i+1)*hold):key.append(dict(route_key(j,v['eye'],v['target']),FovY=v['fovy']))
        frames[n]=j
    route=folder/'route.json'
    write_json(route,{"Version":1,"Keys":key})
    write_json(folder/'settings.json',{"version":1,"volume":0})
    cmd=[stage/'AntRuntime.exe','--rhi=d3d12','--render-hidden','--wait-regions','--photo-mode','--render-hz=60','--pace-render',f'--frames={j}','--resolution=1920x1080','--region-route='+str(route),'--lighting-view=lit','--lighting-preset='+preset,'--frame-capture='+str(folder/'town.ppm'),'--capture-frames='+','.join(map(str,frames.values())),'--timings='+str(folder/'timing.json'),'--log='+str(folder/'player.log'),'--save='+str(folder/'slot.json')]
    log=folder/'console.log'
    run(cmd,log,folder,environment(folder))
    receipt=runtime_result(log)
    if not receipt['success'] or receipt['presented']!=j:
        raise RuntimeError('Incomplete camera survey')
    results={}
    for k,f in frames.items():
        path=path_for(folder,f,j)
        w,h,pixels=ppm(path)
        if (w,h)!=(1920,1080):raise RuntimeError('Unexpected render resolution')
        dest=folder/(k+'.png')
        save_png(dest,w,h,pixels)
        results[k]=dict(frame=f,readback=digest(path),image=digest(dest))
    write_json(folder/'receipt.json',dict(preset=preset,manifest=digest(stage/'Manifest.json'),route=digest(route),shots=results))
    print('verified',folder.name,len(names),'frames:',j,flush=True)

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--preset', choices=('afternoon','blue-hour'), default='afternoon')
    parser.add_argument('--views', nargs='+', choices=DAY)
    args = parser.parse_args()
    selection = args.views or (DAY if args.preset=='afternoon' else DUSK)
    if len(selection)!=len(set(selection)):
        parser.error('Repeated camera in selection')
    shots(args.stage.resolve(strict=True),args.work.resolve(),selection,args.preset)
