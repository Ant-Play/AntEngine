"""Validate staged storefront shading, multi-probe layout and real local lighting."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import sys

HERE=Path(__file__).resolve().parent
SAMPLE=HERE.parents[1]
sys.path.insert(0,str(SAMPLE))
from PrepareArt import digest, write_json
from SourceArt.Promenade.Verify import exports,fixtures,walk
from SourceArt.FoundryWalk.CaptureGrid import locations
from VerifyHarvest import audit,audit_trace


def read(path):
    return json.loads(path.read_bytes())


def atlas(stage,assets,info):
    src=SAMPLE/'Content/Environment/ValleySky.anttex'
    packed=assets[read(src.with_suffix('.antmeta'))['Id']]['File']
    if not (digest(src)==info['atlas']==packed['Sha256']==digest(stage/packed['Path'])):
        raise ValueError('Stale environment map')
    cfg=read(stage/'Game/rendering.json')
    if locations(cfg)!=info['positions']:raise ValueError('Capture grid in package does not match')
    if (len(info['mips'])!=8 or len(info['captures'])!=2*len(info['positions']) or
        cfg['LightingPresets']['afternoon']['ReflectionLayer']!=1 or cfg['LightingPresets']['blue-hour']['ReflectionLayer']!=2):
        raise ValueError('Probe atlas layout changed')
    for name,eye in info['positions'].items():
        for mode in ['afternoon','blue-hour']:
            r=info['captures'][name+'-'+mode]['source']
            if r['manifest']!=info['manifest'] or r['position']!=eye or len(r['frames'])!=6:
                raise ValueError('Incomplete cubemap '+name)
    sky=HERE.parent/'Environment/Dome.anttex'
    if digest(sky)!=info['sky']:raise ValueError('Sky source changed')
    nx,ny=cfg['ReflectionGrid']
    panels=3+(nx*ny+1)//2+(len(cfg['InteriorReflectionBoxes'])+1)//2
    with src.open('rb') as f,sky.open('rb') as g:
        if f.read(17)!=g.read(17):raise ValueError('Mismatched HDR headers')
        for mip in info['mips']:
            w,h,pitch=struct.unpack('<III',g.read(12))
            if (w,h*panels,pitch)!=struct.unpack('<III',f.read(12)):raise ValueError(mip)
            data=f.read(h*panels*pitch)
            if hashlib.sha256(data).hexdigest()!=mip['panels'] or data[:h*pitch]!=g.read(h*pitch):
                raise ValueError('Bad reflection panel or sky pixels')
        if f.read(1) or g.read(1):raise ValueError('Unexpected texture suffix')
    return dict(environment=info['atlas'],grid=[nx,ny],panels=panels,levels=len(info['mips']),
                cameras=len(info['positions']),faces=len(info['captures'])*6,skyPreserved=True)


def check(stage,bake):
    assets={e['Id']:e for e in read(stage/'Manifest.json')['Assets']}
    groupRecords=exports(stage)
    glass=[]
    for group in ('Redbird','MainStreet','StreetNeighbours','Orpheum','PublicRealm'):
        entries=read(SAMPLE/'Content/Imported'/group/'import.antimport.json')['Assets']
        entries={x['Key']:x for x in entries}
        if group in ('Redbird','StreetNeighbours','PublicRealm'):
            page='cafe' if group=='Redbird' else 'district'
            mat=assets[entries['material:walk.'+group.lower()+'.screen.print']['Id']]
            image=entries['texture:srgb:walk.'+group.lower()+'.prints.'+page]['Id']
            if image not in mat['Dependencies']:raise ValueError('No native artwork for '+group)
        if group=='PublicRealm':continue
        for row in entries.values():
            if row['Type']!='Material' or row['DisplayName'] not in (
                    'Pale green plate glass','Upstairs rolled glass','Market display glazing'):continue
            item=assets[row['Id']]
            material=(stage/item['File']['Path']).read_text(encoding='utf-8-sig')
            data=dict(line.split(' = ',1) for line in material.splitlines() if ' = ' in line)
            if (len(item['Dependencies'])!=3 or data['AlphaMode']!='THIN_GLASS' or
                not math.isclose(float(data['GlassThickness']),.0068,rel_tol=1e-5)):
                raise ValueError((group,item['LogicalPath']))
            for field in ('NormalTexture','AlbedoTexture','OrmTexture'):
                if not any(t in data[field] and assets[t]['Type']=='Texture' for t in item['Dependencies']):
                    raise ValueError(field)
            glass.append([group,row['DisplayName']])
    if len(glass)!=5:raise ValueError(glass)
    return dict(manifest=digest(stage/'Manifest.json'),componentCount=fixtures(),exports=groupRecords,
                glass=glass,reflections=atlas(stage,assets,read(bake)))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--work',type=Path,required=True)
    parser.add_argument('--bake',type=Path,default=HERE/'Radiance.json')
    parser.add_argument('--trace',type=Path,action='append',default=[])
    args=parser.parse_args()
    stage=args.stage.resolve(strict=True)
    work=args.work.resolve()
    result=check(stage,args.bake)
    result['lights']=audit(stage)['lightsByScene']
    result['traces']=[audit_trace(t,stage) for t in args.trace]
    result['collision']=walk(stage,work)
    write_json(work/'foundry-walk.json',result)
    print(result['lights'],result['reflections'],result['collision'])


if __name__=='__main__':main()
