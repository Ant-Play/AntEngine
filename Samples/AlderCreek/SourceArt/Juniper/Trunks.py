"""Author the fitted tree collisions with the same editor API as the original district."""
from pathlib import Path
import sys,json,shutil,argparse
sys.path.insert(0,str(Path(__file__).resolve().parent))
from Habitat import Survey,ROOTS,NEW_TREES
from PrepareArt import digest,environment,run,write_json
from TownLayout import Scene,tree_collision


def add_cells(sample,batch,owner,garden):
    inventory=json.loads((sample/'Content/Imported/Canopy/import.antimport.json').read_bytes())['Assets']
    existing={p['Value'] for c in owner['Components']for p in c['Properties']if p['Name']=='StaticMesh'}
    incoming=[a for a in inventory if a['Type']=='StaticMesh' and '.zone.' in a['Key'] and
              a['Key'].startswith('mesh:silver.garden.')==garden and a['AssetPath'] not in existing]
    if not incoming:raise ValueError('Empty cell migration')
    batch.meshes(owner['Id'],incoming)
    return len(incoming)


def migrate(project,editor,work,trees):
    survey=Survey()
    s=project.parent
    path=s/'Content/Scenes/CedarHeights.antscene'
    authored=s/'SourceArt/Districts/Hillside.route.json'
    old=json.loads(path.read_bytes())
    index=json.loads(authored.read_bytes())
    if 'trunks'in index['collision']:raise ValueError('Already fitted')
    work.mkdir(parents=True,exist_ok=False)
    for original in (path,authored):shutil.copyfile(original,work/original.name)
    bark=json.loads(trees.read_bytes())['trees']
    items=[]
    assert len(bark)==len(ROOTS)+len(NEW_TREES)
    for t in bark:
        x,y,z=t['at']
        assert abs(survey.surface(x,y)-z)<.0001
        d=t['diameter']
        items.append(dict(owner=t['owner'],species=t['kind'],at=[x,y,z],diameter=d))
    index['collision']['trunks']=items
    owner=next(a for a in old['Actors'] if a['Label']=='Cedar Heights and the rooftop overlook')
    batch=Scene()
    batch.add('open',path='asset://Game/Scenes/CedarHeights.antscene')
    tree_collision(batch,owner['Id'],index['collision'])
    garden=add_cells(s,batch,owner,True)
    batch.add('save')
    output=work/'trunks.json'
    write_json(output,dict(version=1,commands=batch.commands))
    log=work/'editor.log'
    assert digest(path)==digest(work/path.name) and digest(authored)==digest(work/authored.name)
    run([editor,'--project',project,'--scene-commands',output],log,work,environment(work))
    assert json.loads(log.read_bytes())['ok']
    new=json.loads(path.read_bytes())
    assert old['SceneId']==new['SceneId']
    assert [o['Id']for o in old['Actors']]==[o['Id']for o in new['Actors']]
    before={c['Id']for a in old['Actors']for c in a['Components']}
    after={c['Id']for a in new['Actors']for c in a['Components']}
    assert before.issubset(after) and len(after)-len(before)==len(items)+garden
    write_json(authored,index)
    write_json(work/'after.json',dict(scene=digest(path),survey=digest(authored),trees=digest(trees),count=len(items)))
    print(new['SceneId'],len(items),'tree colliders',garden,'garden cells',flush=True)
    path=s/'Content/Scenes/Startup.antscene'
    old=json.loads(path.read_bytes())
    shutil.copyfile(path,work/path.name)
    owner=next(a for a in old['Actors']if a['Label']=='Main Street, plaza and delivery lane')
    batch=Scene()
    batch.add('open',path='asset://Game/Scenes/Startup.antscene')
    lane=add_cells(s,batch,owner,False)
    batch.add('save')
    output=work/'street.json'
    write_json(output,dict(version=1,commands=batch.commands))
    log=work/'street.log'
    assert digest(path)==digest(work/path.name)
    run([editor,'--project',project,'--scene-commands',output],log,work,environment(work))
    assert json.loads(log.read_bytes())['ok']
    after=json.loads(path.read_bytes())
    assert old['SceneId']==after['SceneId']
    assert [a['Id']for a in old['Actors']]==[a['Id']for a in after['Actors']]
    latest=next(a for a in after['Actors']if a['Id']==owner['Id'])
    prior_ids={c['Id']for c in owner['Components']}
    new_ids={c['Id']for c in latest['Components']}
    assert prior_ids.issubset(new_ids) and len(new_ids)-len(prior_ids)==lane
    write_json(work/'cells.json',dict(startup=digest(path),lane=lane,garden=garden))
    print(after['SceneId'],lane,'street cells',flush=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ('project','editor','work','trees'):parser.add_argument('--'+key,type=Path,required=True)
    args=parser.parse_args()
    migrate(args.project.resolve(),args.editor.resolve(),args.work.resolve(),args.trees.resolve())

