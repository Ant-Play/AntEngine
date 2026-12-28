"""Check the authored seats and the material references in an actual cooked game manifest."""
from pathlib import Path
import argparse
import hashlib
import json
import re


def read(path):
    return json.loads(path.read_bytes())


def digest(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f,'sha256').hexdigest()


def check(sample,stage):
    location = sample/'Content/Scenes/DinerInterior.antscene'
    scene = read(location)
    owner = next(a for a in scene['Actors'] if a['Label']=='Redbird counter and dining room')
    boxes = []
    models = set()
    for c in owner['Components']:
        fields = {v['Name']:v['Value'] for v in c['Properties']}
        if c['Type']=='StaticMeshComponent':
            models.add(fields['StaticMesh'])
        if c['Type']=='BoxColliderComponent':
            y,x,h = fields['Center']
            if 1.6<x<2.36:
                boxes.append((round(y,4),x,h,fields['HalfExtents']))
    expected = [(round(1.94+i*1.03,4),2.09,.54,[.27,.27,.54]) for i in range(5)]
    if sorted(boxes)!=expected:
        raise ValueError(('Seat collision mismatch',boxes))
    manifest = read(stage/'Manifest.json')
    built = {a['LogicalPath']:a for a in manifest['Assets']}
    result = dict(stage=digest(stage/'Manifest.json'), chairs=len(boxes), geometry={}, materials={})
    for group,keys,mats in [
        ('Redbird', ['redbird.counter','redbird.bar'], ['Soda Honed vein cut','Soda Porcelain seafoam',
          'Soda Craquelure','Soda Bottle glaze',
          'Soda Scotch finish','Soda Shellac on white oak','Soda Inlaid red']),
        ('FountainGoods', ['silver.counter.seams','silver.counter.syrup','silver.counter.rail',
                           'silver.counter.coffee','silver.counter.place'],
         ['Soda Oxblood shoulder','Soda Biscuit inset','Soda Claret porcelain','Study CashRegister_01 0',
          'Study wooden_cutting_board 0','Study vintage_electric_kettle 0','Study food_lime_01 0'])]:
        base = sample/'Content/Imported'/group
        rows = read(base/'import.antimport.json')['Assets']
        files = {row['Key']:row for row in rows}
        for k in keys:
            row = files['mesh:'+k]
            if row['AssetPath'] not in models or row['AssetPath'] not in built:
                raise ValueError('Mesh not present in game '+k)
            result['geometry'][k]=row['Id']
        for title in mats:
            row = next(r for r in rows if r['Type']=='Material' and r['DisplayName']==title)
            info = built[row['AssetPath']]['File']
            data = stage/info['Path']
            if digest(data)!=info['Sha256']:
                raise ValueError('Material changed '+title)
            maps = re.findall(r'^(AlbedoTexture|NormalTexture|OrmTexture) = AssetRef\(Id=([^,]+), Path=([^,]+),',
                              data.read_text(encoding='utf8'),re.M)
            if len(maps)!=3:
                raise ValueError('Incomplete PBR inputs '+title)
            for role,ident,path in maps:
                asset = built[path]
                if asset['Id']!=ident or digest(stage/asset['File']['Path'])!=asset['File']['Sha256']:
                    raise ValueError((title,role,path))
            result['materials'][title]={k:i for k,i,_ in maps}
    return result


if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('stage',type=Path)
    p.add_argument('report',type=Path)
    p.add_argument('--sample',type=Path,default=Path(__file__).resolve().parents[2])
    options=p.parse_args()
    stats=check(options.sample,options.stage)
    options.report.write_text(json.dumps(stats,indent=2)+'\n')
    print('Verified',stats['chairs'],'chairs',len(stats['geometry']),'meshes and',len(stats['materials']),'material triples')
