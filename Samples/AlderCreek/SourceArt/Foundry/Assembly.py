"""Attach static and moving groups deterministically to the ordinary Ant scene document."""
import copy
import json
from pathlib import Path
import uuid

from PrepareArt import write_json
from Track import CENTRE, RADIUS, AXLE, TOP, POLES, SPAN, support

def clone(obj):
    return copy.deepcopy(obj)

def put(component,key,value):
    next(p for p in component['Properties'] if p['Name']==key)['Value']=value

def get(component,key):
    return next(p['Value']for p in component['Properties'] if p['Name']==key)

def asset_table(project,name):
    record=json.loads((project/'Content/Imported'/name/'import.antimport.json').read_bytes())
    return {item['Key'][5:]:item['AssetPath'] for item in record['Assets'] if item['Type']=='StaticMesh'}

def properties(a,label):
    a['Label']=label
    put(a,'DebugLabel',label)

def key(scene,name):
    return str(uuid.uuid5(uuid.UUID(scene['SceneId']),'alder.foundry.'+name))

def place(scene,tag,title):
    template=next(a for a in scene['Actors'] if a['Label']=='Market Row and valley approaches')
    actor=clone({n:v for n,v in template.items()if n!='Components'})
    properties(actor,title)
    actor['Id']=key(scene,tag)
    actor['RootComponent']=key(scene,tag+'.root')
    root=clone(template['Components'][0])
    root.update(Id=actor['RootComponent'],Owner=actor['Id'])
    actor['Components']=[root]
    return actor

def mesh(scene,actor,id,path):
    template=next(a for a in scene['Actors'] if a['Label']=='Market Row and valley approaches')
    c=clone(next(v for v in template['Components']if v['Type']=='StaticMeshComponent'))
    c.update(Id=key(scene,id),Owner=actor['Id'],Parent=actor['RootComponent'],
             SiblingOrder=sum(p['Parent']==actor['RootComponent'] for p in actor['Components']))
    put(c,'StaticMesh',path)
    actor['Components'].append(c)
    return c

def append(scene,actor):
    ids={v['Id'] for v in scene['Actors']} | set(scene['ComponentOrder'])
    if {actor['Id'],*(c['Id']for c in actor['Components'])} & ids:
        raise ValueError('Duplicate identity for '+actor['Label'])
    scene['Actors'].append(actor)
    scene['ComponentOrder'].extend(c['Id'] for c in actor['Components'])

def assemble(project,original):
    scene=json.loads(original.read_bytes())
    assets=asset_table(project,'Foundry')
    district=place(scene,'frontages','Foundry Row and Cedar House')
    for name,path in sorted(assets.items()):
        if not name.startswith('foundry.'):raise ValueError(name)
        if not name.startswith('foundry.car.'):
            mesh(scene,district,name,path)
    if 'foundry.rail.span' in assets:
        for i,x in enumerate(POLES):
            if i==SPAN:continue
            y=support(i)
            blocker(scene,district,'rail.stanchion.'+str(i),(y,x,1.127),(.115,.115,1.113))
    append(scene,district)
    if 'foundry.car.saloon' in assets:streetcar(scene,assets)
    walkers(project,scene)
    assert len(set(scene['ComponentOrder']))==sum(len(a['Components'])for a in scene['Actors'])
    write_json(project/'Content/Scenes/Startup.antscene',scene)
    return len(assets)


def translation(c,x,y,z):
    get(c,'RelativeTransform')['Matrix'][12:15]=[x,y,z]

def field(scene,actor,binding,name,value):
    is_string=isinstance(value,str)
    return dict(Type='ManagedStringField'if is_string else 'ManagedNumberField',Owner=actor['Id'],
        Id=key(scene,actor['Id']+'.'+name),Parent=None,SiblingOrder=0,Properties=[
            dict(Name='Active',Type='Bool',Value=True),
            dict(Name='FieldId',Type='String',Value=name),
            dict(Name='Binding',Type='SceneObjectReference',Value=binding['Id']),
            dict(Name='Value',Type='String'if is_string else 'Double',Value=value if is_string else float(value))])

def behaviour(scene,actor,kind,**fields):
    door=next(a for a in scene['Actors'] if a['Label']=='Marigold front door')
    script=clone(next(c for c in door['Components'] if c['Type']=='ManagedComponent'))
    script.update(Owner=actor['Id'],Id=key(scene,actor['Id']+'.script'))
    put(script,'TypeId',kind)
    actor['Components'].append(script)
    for k,v in fields.items():
        actor['Components'].append(field(scene,actor,script,k,v))

def blocker(scene,actor,tag,center,half):
    door=next(a for a in scene['Actors'] if a['Label']=='Marigold front door')
    c=clone(next(c for c in door['Components']if c['Type']=='BoxColliderComponent'))
    c.update(Id=key(scene,tag),Owner=actor['Id'],Parent=actor['RootComponent'],
             SiblingOrder=sum(p['Parent']==actor['RootComponent']for p in actor['Components']))
    put(c,'Kind',1)
    put(c,'CoordinateSpace',0)
    put(c,'Center',list(center))
    put(c,'HalfExtents',list(half))
    translation(c,0.,0.,0.)
    actor['Components'].append(c)

def streetcar(scene,assets):
    a=place(scene,'electric.7','Alder Creek Electric 7')
    translation(a['Components'][0],CENTRE,30.72,TOP)
    mesh(scene,a,'electric.body',assets['foundry.car.saloon'])
    mesh(scene,a,'electric.driver',assets['foundry.car.driver'])
    axles=[]
    for i,offset in enumerate((-AXLE,AXLE)):
        c=mesh(scene,a,'electric.journal.'+str(i),assets['foundry.car.bogie'])
        translation(c,0.,offset,RADIUS)
        axles.append(c['Id'])
    blocker(scene,a,'electric.body.shell',(0.,0.,1.43),(.966,3.244,1.327))
    behaviour(scene,a,'alder.streetcar',front=axles[0],rear=axles[1],radius=RADIUS,speed=3.85)
    append(scene,a)

def walkers(project,scene):
    for name,x,y,dx,offset,pause,look in (
        ('Jean',-4.217,-1.167,8.891,5.912,3.73,180.),
        ('Iris',18.05,-1.544,-5.639,1.816,5.323,180.)):
        if not (project/'Content/Imported'/name/'import.antimport.json').is_file():continue
        a=place(scene,'local.'+name,name+' along the shopfronts')
        translation(a['Components'][0],y,x,.026)
        path,=asset_table(project,name).values()
        mesh(scene,a,'local.'+name+'.person',path)
        behaviour(scene,a,'alder.stroll',distance=dx,offset=offset,pause=pause,look=look)
        append(scene,a)

