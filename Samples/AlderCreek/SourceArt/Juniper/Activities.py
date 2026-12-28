"""Add the interactive furniture and world-space theatre to an existing author project."""
from pathlib import Path
import sys,shutil,json,argparse
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from PrepareArt import digest,environment,run,write_json
import TownLayout as layout


def install(project,editor,work,region):
    work.mkdir(parents=True,exist_ok=False)
    root=project.parent
    scene=root/'Content/Scenes'/(region+'.antscene')
    prior=json.loads(scene.read_bytes())
    shutil.copyfile(scene,work/scene.name)
    commands=layout.Scene()
    commands.add('open',path='asset://Game/Scenes/'+scene.name)
    if region=='DinerInterior':
        layout.diner_booth(commands)
    else:
        inventory=json.loads((root/'Content/Imported/Orpheum/import.antimport.json').read_bytes())
        layout.theatre(commands,{'Orpheum':inventory['Assets']})
    assert not any(a['Label']in commands.aliases for a in prior['Actors'])
    commands.add('save')
    batch=work/'actors.json'
    write_json(batch,dict(version=1,commands=commands.commands))
    log=work/'editor.log'
    assert digest(scene)==digest(work/scene.name)
    run([editor,'--project',project,'--scene-commands',batch],log,work,environment(work))
    result=json.loads(log.read_bytes())
    if not result['ok']:raise RuntimeError(result['error'])
    updated=json.loads(scene.read_bytes())
    assert prior['SceneId']==updated['SceneId']
    ids={a['Label']:a['Id']for a in updated['Actors']}
    assert len(ids)==len(updated['Actors'])==len(prior['Actors'])+len(commands.aliases)
    for a in prior['Actors']:
        assert ids[a['Label']]==a['Id']
    created={key:ids[key]for key in commands.aliases}
    write_json(work/'after.json',dict(scene=digest(scene),batch=digest(batch),created=created))
    print(region,created,flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for key in ('project','editor','work'):p.add_argument('--'+key,type=Path,required=True)
    p.add_argument('--region',choices=['DinerInterior','CinemaQuarter'],required=True)
    args=p.parse_args()
    install(args.project.resolve(),args.editor.resolve(),args.work.resolve(),args.region)

