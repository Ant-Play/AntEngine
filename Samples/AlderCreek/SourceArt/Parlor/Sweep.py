"""Hidden player parallax check. Fixed 60 Hz simulation with every other presented frame retained."""
import json
from pathlib import Path
from math import pi,cos,sin
import argparse
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from VerifyTown import runtime_result,ppm,path_for
from PrepareArt import digest,environment,run,write_json
from TownLayout import route_key


def path(section,t):
    q=.5-.5*cos(t*pi)
    def lerp(a,b):
        return tuple(x*(1-q)+y*q for x,y in zip(a,b))
    if section=='bell':
        eye=lerp((16.191,1.386,1.678),(16.196,2.762,1.617))
        return eye,(17.131,2.097,1.395),42
    if section=='chrome':
        eye=lerp((16.347,6.215,1.549),(16.426,4.709,1.469))
        return eye,(17.17,5.391,1.371),40
    if section=='coffee':
        return (16.512,5.835,1.405),(17.038,6.013,1.234),32
    if section=='window':
        return lerp((14.387,6.54,1.605),(14.075,2.46,1.548)),(16.41,.558,1.538),52
    if section=='outside':
        return (1.72,-11.576,1.552),(-.3,-15.17,1.774),61
    raise ValueError(section)


def record(stage,work,section,hold=216,width=1920):
    work.mkdir(parents=True,exist_ok=False)
    warm=80
    steps=list(range(1,hold+warm+1))
    captures=steps[warm+1::2]
    keys=[]
    for i in steps:
        eye,at,fov=path(section,max(0,(i-warm)/hold))
        keys.append(dict(route_key(i,eye,at),FovY=fov))
    write_json(work/'route.json',{'Version':1,'Keys':keys})
    write_json(work/'settings.json',{'version':1,'volume':0})
    cmd=[stage/'AntRuntime.exe','--render-hidden','--rhi=d3d12','--photo-mode','--wait-regions','--render-hz=60',
         '--resolution='+str(width)+'x'+str(width*9//16),'--frames='+str(steps[-1]),'--lighting-preset=afternoon',
         '--region-route='+str(work/'route.json'),'--save='+str(work/'private.json'),'--log='+str(work/'engine.log'),
         '--timings='+str(work/'timing.json'),'--frame-report',
         '--frame-capture='+str(work/'town.ppm'),'--capture-frames='+','.join(map(str,captures))]
    run(cmd,work/'console.log',work,environment(work))
    r=runtime_result(work/'console.log')
    if not r['success'] or r['presented']!=steps[-1] or r['additiveRegions']['failures']:
        raise ValueError('Incomplete sweep')
    reports=[]
    for ln in (work/'console.log').read_text(encoding='utf8',errors='replace').splitlines():
        if ln.startswith('AntRenderFrameReport '):
            d=json.loads(ln.partition(' ')[2])
            reports.append({key:d.get(key) for key in ('frame','thinGlassDraws','refractivePackets','opaqueRadianceCopies','ripplePackets','vaporPackets')})
    if not reports:raise ValueError('No draw report')
    items=[]
    for t in captures:
        p=path_for(work,t,steps[-1])
        items.append(dict(tick=t,file=p.name,sha256=digest(p)))
    write_json(work/'record.json',dict(version=1,stage=digest(stage/'Manifest.json'),route=digest(work/'route.json'),
        section=section,frames=items,simulationHz=60,captureHz=30,draws=reports))
    print(section,len(items),reports[-1],flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('stage',type=Path)
    p.add_argument('work',type=Path)
    p.add_argument('sections',nargs='+',choices=['bell','chrome','coffee','window','outside'])
    opt=p.parse_args()
    for section in opt.sections:
        record(opt.stage.resolve(strict=True),opt.work.resolve()/section,section,
               36 if section=='outside' else 216,1280 if section=='outside' else 1920)
