"""Extend the R24 scene tables without reserializing actor identities."""
from pathlib import Path
import json
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from TownLayout import ant, south_fixtures, booth_lights
from SourceArt.Promenade.Lighting import actor, props, shine, across, add


def append(scene, owner, key, light, radius, length, horizontal):
    if length>2*light[3] or min(length,radius)<0:
        raise ValueError(f'Invalid emitter extent on {key}')
    template=next(c for c in owner['Components'] if c['Type']=='SpotLightComponent'
                  and 'SourceLength' not in props(c))
    c=add(owner,template,'walk.'+key)
    shine(c,light,radius,length)
    if horizontal:across(c)
    scene['ComponentOrder'].append(c['Id'])


def build(path,source):
    scene=json.loads((source/path.name).read_bytes())
    if path.name=='Rendering.json':
        scene['ReflectionBox'][3]=8.05
        scene['ReflectionGrid']=[1,6]
    else:
        if path.stem=='Startup':
            owner=actor(scene,'Main Street, plaza and delivery lane')
            for light,radius,length in south_fixtures():
                x,y,z=light[0]
                if z<2:
                    append(scene, owner, f'shelf.{x:.4f}.{z}',light,radius,length,True)
        elif path.stem=='DinerInterior':
            owner=actor(scene,'Redbird counter and dining room')
            for light in booth_lights():
                x,y,z=light[0]
                if x < -4:
                    append(scene, owner, f'art.{y}',light,.059,.753,False)
        else:raise ValueError(path.name)
        ids=[c['Id'] for a in scene['Actors'] for c in a['Components']]
        if len(ids)!=len(set(ids)) or sorted(ids)!=sorted(scene['ComponentOrder']):
            raise ValueError('Lost or duplicated component')
    if path.resolve()==(source/path.name).resolve():raise ValueError('Source and target coincide')
    tmp=path.with_suffix('.r25part')
    with tmp.open('x',encoding='utf-8',newline='\n') as out:
        json.dump(scene,out,ensure_ascii=False,indent=2)
        out.write('\n')
    tmp.replace(path)


def paths(project):
    return [project/'Content/Scenes'/(name+'.antscene') for name in ('Startup','DinerInterior')]+[project/'Config/Rendering.json']


if __name__=='__main__':
    for path in paths(Path(sys.argv[2])):build(path,Path(sys.argv[1]))
