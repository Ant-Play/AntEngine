"""Counterfactual. Only authored GlassThickness fields may differ between these two virtual stages."""
import json
from pathlib import Path
import sys
import re
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from VerifyTown import ppm,path_for
from PrepareArt import digest,write_json


def read(p):
    return json.loads(p.read_bytes())


def compare(treatment,control,a,b):
    def assets(stage):
        return {f['LogicalPath']:f for f in read(stage/'Manifest.json')['Assets']}
    first,second=assets(treatment),assets(control)
    if first.keys()!=second.keys():
        raise ValueError('Asset sets differ')
    edited=[]
    for k in first:
        if first[k]==second[k]:
            continue
        if not k.startswith('asset://Game/Imported/FountainGoods/') or not k.endswith('.antmat'):
            raise ValueError(k)
        left=(treatment/first[k]['File']['Path']).read_text(encoding='utf8')
        right=(control/second[k]['File']['Path']).read_text(encoding='utf8')
        def fields(text):
            return {key.strip():value.strip() for key,value in (line.split('=',1) for line in text.splitlines() if '=' in line)}
        l,r=fields(left),fields(right)
        if not float(l.pop('GlassThickness'))>0 or float(r.pop('GlassThickness',0))!=0:
            raise ValueError('No optical depth change')
        if l!=r:
            raise ValueError('Changed unrelated parameters in '+k)
        edited.append(k)
    if len(edited)!=6:raise ValueError(edited)
    for name in ['AntRuntime.exe','Shaders/AntBuiltin.ashlib','Game/rendering.json','Game/AlderCreek.Game.dll']:
        if digest(treatment/name)!=digest(control/name):raise ValueError(name)
    captures=[read(d/'captures.json') for d in [a,b]]
    if captures[0]['route']!=captures[1]['route'] or captures[0]['preset']!=captures[1]['preset']:
        raise ValueError('Views differ')
    for data,folder in zip(captures,(treatment,control)):
        if data['stage']!=digest(folder/'Manifest.json'):raise ValueError('Stale render')
    measures={}
    for key,c in captures[0]['views'].items():
        t=c['frame']
        n=max(v['frame']for v in captures[0]['views'].values())
        def image(d):
            w,h,data=ppm(path_for(d,t,n))
            return np.frombuffer(data,np.uint8).reshape(h,w,3).astype('i2')
        delta=np.abs(image(a)-image(b)).max(axis=2)
        measures[key]=dict(pixelsChangedByAtLeast8=int((delta>=8).sum()),p99=float(np.percentile(delta,99)),
                           meanAbsMaxChannel=float(delta.mean()))
    if measures['cake']['pixelsChangedByAtLeast8']<500:
        raise ValueError('No measurable difference in glass view')
    return dict(materials=edited,route=captures[0]['route'],views=measures)


if __name__=='__main__':
    work=Path(sys.argv[1]).resolve()
    data=compare(work/'issue/PortableStage',work/'control/Stage',work/'screens/final-service',work/'screens/control')
    write_json(work/'checked/ab-glass.json',data)
    print('Comparison',data['views']['cake'])
