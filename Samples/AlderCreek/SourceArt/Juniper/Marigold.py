"""Apply the Marigold entrance to the surveyed layout without changing any existing actor ID."""
from pathlib import Path
import argparse,sys,shutil,json
here=Path(__file__).resolve()
sample=here.parents[2]
sys.path.insert(0,str(sample))
import TownLayout as layout
from PrepareArt import digest,write_json,environment,run


def replace_boxes(survey):
    # Survey coordinates are in Blender metres. Keep the upstairs, back of
    # house and adjoining store solid. The player can stand behind either case.
    old=[r for r in survey['boxes'] if r[0][:2]==[-.44,3.56]]
    menu=[r for r in survey['boxes'] if r[0][:2]==[-.991,-.419]]
    if len(old)!=1 or len(menu)!=1:raise ValueError('Expected unmodified Foxtail survey')
    replacements=[
        [[-.44,4.56,3.14],[6.295,5.12,7.0]],
        [[-.44,1.,4.685],[6.295,2.,3.91]],
        [[-.44,1.,-.094],[6.295,2.,.24]],
        [[-3.423,1.,1.37],[.331,2.,2.86]],[[2.543,1.,1.37],[.331,2.,2.86]],
        [[-2.344,.365,1.25],[2.482,.73,2.57]],[[1.464,.365,1.25],[2.482,.73,2.57]],
        [[-.44,1.91,.116],[5.496,.195,.218]]]
    for r in replacements:assert all(x>0 for x in r[1])
    survey['boxes'][survey['boxes'].index(old[0])]=replacements[0]
    survey['boxes'].extend(replacements[1:])
    menu[0][0][0]=round(menu[0][0][0]-.867,6)
    return replacements,menu[0]


def apply(project,editor,work):
    root=project.parent
    path=root/'Content/Scenes/Startup.antscene'
    survey=root/'SourceArt/Districts/MainStreet.route.json'
    work.mkdir(parents=True,exist_ok=False)
    for f in (path,survey):shutil.copyfile(f,work/f.name)
    prior=json.loads(path.read_bytes())
    actors={a['Label']:a for a in prior['Actors']}
    assert 'Marigold front door' not in actors
    fixtures=actors['Market Row and valley approaches']
    group=json.loads(survey.read_bytes())
    additions,menu=replace_boxes(group)
    b=layout.Scene()
    b.add('open',path='asset://Game/Scenes/Startup.antscene')
    def move(old,row):
        ids=[c['Id']for c in fixtures['Components'] if c['Type']=='BoxColliderComponent' and
            any(p['Name']=='Center' and p['Value'][:2]==old for p in c['Properties'])]
        assert len(ids)==1
        center,size=row
        b.props(ids[0],Center=layout.ant(center),HalfExtents=[v*.5 for v in layout.ant(size)])
    move([3.56,-.44],additions[0]);move([-.419,-.991],menu)
    for center,size in additions[1:]:b.box(fixtures['Id'],center,size)
    door=json.loads((root/'Content/Imported/EntryDoor/import.antimport.json').read_bytes())
    layout.marigold_entrance(b,{'EntryDoor':door['Assets']})
    b.add('save')
    local=work/'open-bakery.json'
    write_json(local,dict(version=1,commands=b.commands))
    assert digest(path)==digest(work/path.name) and digest(survey)==digest(work/survey.name)
    log=work/'editor.log'
    run([editor,'--project',project,'--scene-commands',local],log,work,environment(work))
    data=json.loads(log.read_bytes())
    if not data['ok']:raise ValueError(data.get('error','Editor command failed'))
    latest=json.loads(path.read_bytes())
    assert latest['SceneId']==prior['SceneId']
    owners={o['Id']:o for o in latest['Actors']}
    for actor in prior['Actors']:
        other=owners[actor['Id']]
        assert actor['Label']==other['Label']
        assert {c['Id']for c in actor['Components']}<={c['Id']for c in other['Components']}
    created,=set(owners)-{o['Id']for o in prior['Actors']}
    assert owners[created]['Label']=='Marigold front door'
    write_json(survey,group)
    write_json(work/'after.json',dict(actor=created,scene=digest(path),survey=digest(survey),batch=digest(local)))
    print(created,digest(path),flush=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for k in ('project','editor','work'):parser.add_argument('--'+k,type=Path,required=True)
    flags=parser.parse_args()
    apply(flags.project.resolve(),flags.editor.resolve(),flags.work.resolve())

