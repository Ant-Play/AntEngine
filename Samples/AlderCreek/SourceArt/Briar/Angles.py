"""D3D12 head and upper-body cameras. All four shots are inside the existing idle clip."""
from pathlib import Path
import json,sys
sample=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(sample))
from PrepareArt import run,environment,digest,write_json
from VerifyTown import runtime_result,path_for,ppm,save_png
from TownLayout import route_key
from TownRoutes import VIEWPOINTS

def views():
    # Eye and focus offsets are actor-relative vectors expressed in metres.
    return [('right',444,[-.836,.491,1.576],[-.09,0,1.547],23.1),
            ('left',484,[-.989,-.538,1.609],[-.07,0,1.54],23.5),
            ('turn',542,[-.309,.918,1.582],[-.07,0,1.543],27.5),
            ('uniform',589,[-1.36,.431,1.589],[-.06,0,1.354],36.2)]

def readbacks(stage,folder,preset):
    folder.mkdir(parents=True,exist_ok=False)
    data=json.loads((stage/'Game/Tours/Subjects.json').read_bytes())['Shots']['nora']
    actor=data['Subject']['Actor']
    keys=[]
    first=1
    for name,last,eye,focus,yfov in views():
        for step in (first,last):
            entry=route_key(step,*VIEWPOINTS['nora'])
            entry.update(FovY=yfov,Subject=dict(Actor=actor,EyeOffset=eye,FocusOffset=focus))
            keys.append(entry)
        first=last+1
    route=folder/'route.json'
    write_json(route,dict(Version=1,Keys=keys))
    out=folder/'console.log'
    frames=views()[-1][1]
    command=[stage/'AntRuntime.exe','--render-hidden','--rhi=d3d12','--wait-regions','--render-hz=60','--photo-mode',
         '--resolution=1920x1080','--frames='+str(frames),'--lighting-preset='+preset,'--region-route='+str(route),
         '--capture-frames='+','.join(str(v[1])for v in views()),'--frame-capture='+str(folder/'town.ppm'),
         '--log='+str(folder/'player.log'),'--save='+str(folder/'private.json'),'--timings='+str(folder/'timing.json')]
    run(command,out,folder,environment(folder))
    result=runtime_result(out)
    if not result['success']or result['presented']!=frames or result['additiveRegions']['failures']:
        raise RuntimeError('Character review did not finish')
    files={}
    for name,frame,*_ in views():
        src=path_for(folder,frame,frames)
        target=folder/(name+'.png')
        width,height,rgb=ppm(src)
        if (width,height)!=(1920,1080):raise ValueError('Unexpected resolution')
        save_png(target,width,height,rgb)
        files[name]=dict(tick=frame,pixels=digest(src),image=digest(target))
    write_json(folder/'captures.json',dict(stage=digest(stage/'Manifest.json'),route=digest(route),
               preset=preset,actor=actor,shots=files))

if __name__=='__main__':
    stage,folder,preset=sys.argv[1:]
    readbacks(Path(stage).resolve(strict=True),Path(folder).resolve(),preset)
