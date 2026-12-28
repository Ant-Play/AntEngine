"""Prove the production room is using the same inputs as the lighting and optics tests."""
from pathlib import Path
import sys
import hashlib
import json
import math
import struct
import re
from collections import Counter
import argparse

sample=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(sample))
from PrepareArt import digest,write_json
from Lighting import DETAIL
from VerifyHarvest import audit as harvest


def read(path):
    return json.loads(path.read_bytes())


def check_atlas(archive,live):
    rows=[]
    with archive.open('rb') as first,live.open('rb') as second:
        if first.read(17)!=second.read(17):
            raise ValueError('Changed environment format')
        for mip in range(8):
            width,h,pitch=struct.unpack('<III',first.read(12))
            w,h2,p=struct.unpack('<III',second.read(12))
            if width!=w or width!=2048>>mip or pitch!=p or h!=width*2 or h2!=5*width//2:
                raise ValueError('Invalid panel size')
            size=pitch*width//4
            old=first.read(8*size)
            new=second.read(10*size)
            if len(new)!=10*size or len(old)!=8*size or old[:6*size]!=new[:6*size] or old[7*size:]!=new[7*size:8*size]:
                raise ValueError('Sky, street or theater changed')
            if old[6*size:7*size]==new[6*size:7*size]:
                raise ValueError('Unchanged diner capture')
            rows.append(dict(width=w,height=h2,checksum=hashlib.sha256(new).hexdigest()))
        if first.read(1) or second.read(1):
            raise ValueError('Extra mip data')
    return rows


def inspect(old,stage,backup):
    old_doc,doc=(read(p/'Manifest.json') for p in (old,stage))
    def items(manifest):
        return {r['LogicalPath']:r for r in manifest['Assets']}
    a,b=map(items,(old_doc,doc))
    def scope(key):
        for group in ('Redbird','FountainGoods'):
            if key.startswith('asset://Game/Imported/'+group+'/'):
                return group
        if key=='asset://Game/Scenes/DinerInterior.antscene':
            return 'DinerInterior'
        if key=='asset://Game/Environment/ValleySky.anttex':
            return 'Environment'
        return key
    changed=Counter(scope(k)for k in set(a)|set(b) if a.get(k)!=b.get(k))
    # Existing spotlights in the startup scene now serialize SourceLength=0.
    # Compare the complete scene after dropping only that specific default.
    startup='asset://Game/Scenes/Startup.antscene'
    inherited=0
    if startup in changed:
        before=read(old/a[startup]['File']['Path'])
        after=read(stage/b[startup]['File']['Path'])
        for actor in after['Actors']:
            for c in actor['Components']:
                if c['Type']!='SpotLightComponent':
                    continue
                fields=c['Properties']
                count=len(fields)
                c['Properties']=[field for field in fields if not (field.get('Name')=='SourceLength'
                    and field.get('Type')=='Float' and field.get('Value')==0)]
                inherited+=count-len(c['Properties'])
        if not inherited or before!=after:
            raise ValueError('Unrelated startup scene change')
        del changed[startup]
    if set(changed)!={'Redbird','FountainGoods','DinerInterior','Environment'}:
        raise ValueError('Unexpected room delta '+str(changed.most_common(15)))
    playerShader=all(digest(old/f)!=digest(stage/f)for f in ('AntRuntime.exe','Shaders/AntBuiltin.ashlib'))
    manifest=read(sample/'SourceArt/Published/manifest.json')['Assets']
    ids={}
    profiles={}
    for group in ('Redbird','FountainGoods'):
        path=Path('Content/Imported')/group
        def mapping(base):
            return {t['Key']:(t['Id'],t['File'])for t in read(base/path/'import.antimport.json')['Assets']
                    if t['Type']=='StaticMesh'}
        if mapping(backup)!=mapping(sample):
            raise ValueError('Mesh identity changed')
        ids[group]=len(mapping(sample))
        record=manifest[group]
        if record['blendSHA256']!=digest(sample/'SourceArt/Architecture'/(group+'.blend')):
            raise ValueError('Blender source changed')
        for t in read(sample/path/'import.antimport.json')['Assets']:
            if t['Type']!='Material':continue
            name=t['DisplayName']
            raw=(sample/path/t['File']).read_text(encoding='utf8')
            values={k:float(v) for k,v in re.findall(r'^(GlassThickness|GlassIor|VaporDensity|SurfaceRipple|DiffuseWrap) = ([^\r\n]+)',raw,re.M)}
            if any(v>0 for k,v in values.items() if k!='GlassIor'):
                material=b[t['AssetPath']]['File']
                contents=(stage/material['Path']).read_bytes()
                if hashlib.sha256(contents).hexdigest()!=material['Sha256']:raise ValueError('Bad staged material')
                for k,v in values.items():
                    deployed=re.search('^'+k+r' = ([^\r\n]+)',contents.decode('utf8'),re.M)
                    if not deployed or not math.isclose(float(deployed[1]),v,rel_tol=1.e-5):
                        raise ValueError((name,k,v))
                profiles[name]=values
    for name,field in [('Redbird pressed flint','GlassThickness'),('Warm meniscus','SurfaceRipple'),
                       ('Study carrot_cake 0','DiffuseWrap'),('Soda Morning roast','SurfaceRipple'),
                       ('Tab top cotton','DiffuseWrap'),('Fresh steam','VaporDensity')]:
        if profiles[name][field]<=0:raise ValueError(name)
    cfg=read(stage/'Game/rendering.json')
    if cfg['InteriorReflectionBoxes'][2:]!=list(map(list,DETAIL.values())):
        raise ValueError('Incorrect reflection boxes')
    scene=read(sample/'Content/Scenes/DinerInterior.antscene')
    row=next(a for a in scene['Actors']if a['Label']=='Redbird counter and dining room')
    lamps=[v['Value'] for light in row['Components'] if light['Type']=='SpotLightComponent'
           for v in light['Properties'] if v['Name']=='SourceLength']
    if len(lamps)!=3 or any(abs(x-1.83)>.001 for x in lamps):raise ValueError('Incorrect strip lights')
    key='asset://Game/Environment/ValleySky.anttex'
    checks=check_atlas(old/a[key]['File']['Path'],stage/b[key]['File']['Path'])
    return dict(spatial=dict(meshIDs=ids,lampLengths=lamps,mips=checks,activeBoxes=cfg['InteriorReflectionBoxes']),
                optical=profiles,differences=dict(oldAssetCount=len(a),assetCount=len(b),differenceByGroup=changed,
                zeroLengthDefaults=inherited,differentPlayerAndShaders=playerShader,gameCodeUntouched=digest(old/'Game/AlderCreek.Game.dll')==digest(stage/'Game/AlderCreek.Game.dll')))


if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('old',type=Path)
    p.add_argument('candidate',type=Path)
    p.add_argument('backup',type=Path)
    p.add_argument('output',type=Path)
    args=p.parse_args()
    data=inspect(args.old,args.candidate,args.backup)
    for name,values in data.items():write_json(args.output/(name+'.json'),values)
    write_json(args.output/'lighting.json',harvest(args.candidate))
    print('Room',data['differences'],len(data['optical']),'optical surfaces verified')
