"""Add the original receiving bay once, using the project's editor command protocol."""
from pathlib import Path
import json
import sys

HERE = Path(__file__).resolve().parent
SAMPLE = HERE.parents[1]
sys.path.insert(0, str(SAMPLE))
from BuildTown import TownBuild, tools_in
from PrepareArt import write_json
from TownLayout import Scene, ant


def author(tools, work):
    builder = TownBuild(tools, work, work)
    project = builder.root
    source = project / 'Content/Scenes/DinerInterior.antscene'
    previous = json.loads(source.read_bytes())
    if any(a['Label'].startswith('Produce / ') for a in previous['Actors']):
        raise ValueError('Receiving bay already installed in this scene')
    manifest = project / 'Content/Imported/Receiving/import.antimport.json'
    assets = json.loads(manifest.read_bytes())['Assets']
    regions = json.loads((project / 'Config/regions.json').read_bytes())['Regions']
    origin = next(r['Origin'] for r in regions if r['Scene'].endswith('/DinerInterior.antscene'))
    scene = Scene()
    scene.add('open', path='asset://Game/Scenes/DinerInterior.antscene')

    def body(label, location, size, mesh=None, motion=0, **settings):
        local = tuple(value-offset for value, offset in zip(location, ant(origin)))
        owner = scene.actor('Produce / ' + label, local)
        if mesh:
            scene.meshes(owner, assets, lambda key: key == 'mesh:foundry.receiving.' + mesh)
        scene.box(owner, (0,0,0), size)
        component = scene.component(owner, 'RigidBodyComponent')
        scene.props(component, Motion=motion, **settings)
        return owner

    body('receiving deck', (5.08,14.865,.46), (1.92,2.69,.20), 'deck')
    body('landing', (6.73,15.575,.46), (1.38,1.27,.20))
    for i, x in enumerate((4.17,5.99)):
        body(f'side rail {i}', (x,14.875,.657), (.087,2.64,.194))
    for i, y in enumerate((13.569,16.154)):
        body(f'wheel stop {i}', (5.08,y,.655), (1.73,.091,.19))
    for i, x in enumerate((6.072,7.388)):
        body(f'guide {i}', (x,14.035,.616), (.081,1.83,1.14))
    lift = body('freight lift', (6.73,13.985,.08), (1.2,1.84,.12), 'table', 1,
                Travel=[0,0,.42], Period=7.2, Friction=.83)
    scene.box(lift, (0,0,.82), (1.10,1.58,1.5), kind=2)
    body('swing gate', (6.70,14.992,1.02), (1.124,.072,.83), 'gate', 2, MassKg=13,
         HingeOffset=ant((.562,0,0)), HingeAxis=[0,0,1], HingeLimit=71, HingeFriction=1.75)
    for i, (x,y,z) in enumerate(((5.445,14.05,.783),(5.437,14.05,1.235),(4.625,15.12,.812))):
        body(f'apple bin {i+1}', (x,y,z), (.60,.52,.42), 'bin', 2, MassKg=7+i, Friction=.58)
    scene.add('save')
    batch = work / 'commands/Receiving.json'
    write_json(batch, {'version':1, 'commands':scene.commands})
    result = builder.invoke('author-Receiving', [tools_in(tools, 'AntEditor'), '--project', builder.project,
                            '--scene-commands', batch], True)
    if not result['ok']:
        raise RuntimeError(result['error'])
    data = json.loads(source.read_bytes())
    original = {a['Id'] for a in previous['Actors']}
    if not original.issubset({a['Id'] for a in data['Actors']}) or data['SceneId'] != previous['SceneId']:
        raise RuntimeError('Existing scene or actor identities changed')
    ids = {a['Label']:a['Id'] for a in data['Actors'] if a['Id'] not in original}
    if len(ids) != 13:
        raise ValueError(ids)
    write_json(work / 'authoring/Receiving.json', ids)
    print('Authored',len(ids),'actors in',source)


if __name__ == '__main__':
    author(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:]))
