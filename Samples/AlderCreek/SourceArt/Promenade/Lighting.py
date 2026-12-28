"""One-way migration from the pre-Promenade scenes, with fixed identities for added fittings."""
from copy import deepcopy
import json
from pathlib import Path
import sys
from uuid import uuid5, UUID

sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from TownLayout import ant, AWNING_LAMPS, COFFEE_STATION, market_lights, booth_lights, south_fixtures, aisle_lights


def props(c):
    return {p['Name']:p for p in c['Properties']}


def actor(scene,name):
    owner,=[a for a in scene['Actors'] if a['Label']==name]
    return owner


def add(owner,template,key):
    components=owner['Components']
    new=deepcopy(template)
    identity=str(uuid5(UUID(owner['Id']),'promenade.'+key))
    if any(c['Id']==identity for c in components):
        raise ValueError('Fixture is already present')
    new.update(Id=identity,Owner=owner['Id'],Parent=owner['RootComponent'],
               SiblingOrder=max(c['SiblingOrder'] for c in components)+1)
    components.append(new)
    return new


def across(c):
    # Row-major transform, +X down, +Z along the display.
    props(c)['RelativeTransform']['Value']['Matrix'][:12]=[0.,0.,-1.,0.,-1.,0.,0.,0.,0.,1.,0.,0.]


def shine(c,light,radius,length=0):
    pos,color,power,distance=light
    values=props(c)
    values['RelativeTransform']['Value']['Matrix'][12:15]=ant(pos)
    for key,value in [('Color',[*color,1.]),('Intensity',power),('Range',distance),('SourceRadius',radius)]:
        values[key]['Value']=value
    if length:
        if 'SourceLength' in values:values['SourceLength']['Value']=length
        else:c['Properties'].append(dict(Name='SourceLength',Type='Float',Value=length))


def street(scene):
    north=actor(scene,'Market Row and valley approaches')
    realm=actor(scene,'Main Street, plaza and delivery lane')
    template=deepcopy(next(c for c in realm['Components'] if c['Type']=='SpotLightComponent'))
    for x in AWNING_LAMPS:
        item,=[c for c in north['Components'] if c['Type']=='PointLightComponent' and
               props(c)['RelativeTransform']['Value']['Matrix'][12:15]==[-.5,x,2.19]]
        item.update(Type=template['Type'],Properties=deepcopy(template['Properties']))
        light,=[f for f in market_lights() if f[0][0]==x]
        shine(item,light,.132)
    for light,radius,length in south_fixtures():
        x,y,z=light[0]
        item=add(realm,template,f'shop.{x:.4f}.{y:.4f}')
        shine(item,light,radius,length)
        if length:across(item)
    theatre=actor(scene,'Marquee lamps and Redbird aisle pendants')
    for light in aisle_lights():
        if light[0][1]>-1:continue
        item,=[c for c in theatre['Components'] if c['Type']=='PointLightComponent' and
               props(c)['RelativeTransform']['Value']['Matrix'][12:15]==ant(light[0])]
        item.update(Type=template['Type'],Properties=deepcopy(template['Properties']))
        shine(item,light,.188,3.34)
        across(item)


def diner(scene):
    room=actor(scene,'Redbird counter and dining room')
    col=next(c for c in room['Components'] if c['Type']=='BoxColliderComponent')
    values=props(add(room,col,'coffee'))
    center,size=COFFEE_STATION
    values['Center']['Value']=ant(center)
    values['HalfExtents']['Value']=[v/2 for v in ant(size)]
    lamp,=[c for c in room['Components'] if c['Type']=='SpotLightComponent' and
           props(c)['RelativeTransform']['Value']['Matrix'][12:15]==[7.414,-1.764,2.738]]
    light,=[f for f in booth_lights() if f[0][1]>7]
    shine(lamp,light,.092,2.278)
    for c in room['Components']:
        if c['Type']=='SpotLightComponent' and 'SourceLength' in props(c):
            matrix=props(c)['RelativeTransform']['Value']['Matrix']
            if matrix[13]<4.:across(c)


def revise(source,destination):
    for name,apply in (('Startup',street),('DinerInterior',diner)):
        old=source/(name+'.antscene')
        new=destination/old.name
        if old.resolve()==new.resolve():raise ValueError('Provide an independent output directory')
        scene=json.loads(old.read_bytes())
        original_ids={c['Id'] for a in scene['Actors'] for c in a['Components']}
        if len(scene['ComponentOrder'])!=len(original_ids) or set(scene['ComponentOrder'])!=original_ids:
            raise ValueError('Source component table is not a permutation')
        apply(scene)
        ids=[c['Id'] for a in scene['Actors'] for c in a['Components']]
        if len(set(ids))!=len(ids):raise ValueError('Duplicate component')
        scene['ComponentOrder'].extend(key for key in ids if key not in original_ids)
        if set(ids)!=set(scene['ComponentOrder']):raise ValueError('Missing existing component')
        destination.mkdir(parents=True,exist_ok=True)
        tmp=new.with_suffix('.r24-part')
        with tmp.open('x',encoding='utf-8',newline='\n') as out:
            json.dump(scene,out,indent=2,ensure_ascii=False)
            out.write('\n')
        tmp.replace(new)


if __name__=='__main__':
    revise(*map(Path,sys.argv[1:]))
