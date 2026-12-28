"""One-time M41 -> M42 authoring. Run on a private TownBuild project after importing Nursery."""
import hashlib
import json
from pathlib import Path
import sys

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from BuildTown import TownBuild, tools_in
from PrepareArt import digest, write_json
from TownLayout import Scene, ant


def read(path):
    return json.loads(path.read_bytes())


def classify(key):
    if '.alder.' in key or key.startswith('mesh:silver.trees.lane'): return 6
    if key.startswith(('mesh:district.horizon.woodland.', 'mesh:street.pine-belt.', 'mesh:silver.trees.pine.')): return 2
    if key.endswith('.blooms') or key.startswith('mesh:harvest.garden.slope.'): return 5
    if key.startswith(('mesh:street.garden.', 'mesh:silver.garden.shrubs')) or key.endswith('.garden'): return 3
    return None


def components(data):
    return {c['Id']:c for a in data['Actors'] for c in a['Components']}


def migrate(path, assets, pilot):
    data = read(path)
    changed = []
    for key, c in components(data).items():
        if c['Type'] != 'StaticMeshComponent':
            continue
        mesh = next(p['Value'] for p in c['Properties'] if p['Name'] == 'StaticMesh')
        name = assets.get(mesh, '')
        if pilot and not name.startswith(('mesh:district.street.alder.02.', 'mesh:district.street.flowerbox.02.')):
            continue
        species = classify(name)
        if not species:
            continue
        c['Type'] = 'FoliageComponent'
        seed = int(hashlib.sha256(key.encode('ascii')).hexdigest()[:8], 16)
        for prop, value in [('Species', species), ('PlantSeed', seed), ('DetailLayer', 0), ('CullDistance', 0.)]:
            c['Properties'].append(dict(Name=prop, Type='Float' if prop=='CullDistance' else 'UInt64', Value=value))
        changed.append(key)
    if not changed or (pilot and len(changed)!=3):
        raise ValueError(('unexpected number of selected plant components', len(changed)))
    write_json(path, data)
    return changed


def brush(meshes, name, xyz, seed, *, count=1, radius=0., spacing=0., scale=1., yaw=0., project=True, exclude=()):
    species = ('willow','pine','currant','poppy','phlox').index(name)+1
    ranges = (0,32,12) if species<=2 else (55,20,7) if species==3 else (35,14,5)
    layers = [dict(asset=meshes['mesh:nursery.'+name+'.'+level], distance=d)
              for level, d in zip(('silhouette','middle','near'), ranges)]
    return dict(center=ant(xyz), count=count, radius=radius, spacing=spacing, scale=scale, yaw=yaw,
                label='Nursery / '+name, seed=seed, species=species, project=project, layers=layers,
                exclude=[ant(disk) for disk in exclude])


def layout(scene, meshes):
    if scene == 'Startup':
        # Planted inside the five existing boxes. Keep their timber, soil and collision.
        planters = [(-6.54,-.61,1.35),(6.46,-.68,1.36),(10.1,-.38,1.64),(-7.29,-11.08,1.36),(18.9,-2.32,1.35)]
        for i,(x,y,width) in enumerate(planters):
            for j, offset in enumerate((-.32, .04, .296)):
                yield brush(meshes, ('poppy','phlox')[(i+j)%2], (x+offset*width,y+.098*(-1)**j,.485),
                            600+i*10+j, project=False, scale=1.2-.094*j, yaw=49*i+133*j)
        return
    # Cedar Heights local coordinates. Keep the survey ramp, porches and original tree roots clear.
    for i,(x,y,z) in enumerate([(-7.8, 31.5, 2.4), (-8.65, 35, 2.6), (-4.75, 36, 2.85),
                                (2.09, 19.33, 1.7), (2.66, 23.52, 1.9), (-9.71, 13.18, .65),
                                (15.4, 14.6, 1.6), (14.7, 18.7, 1.9), (14.9, 29.21, 2.8)]):
        yield brush(meshes,'willow' if i in (3,4,5) else 'pine',(x,y,z),7070+i,scale=.94+.085*(i%4),yaw=37*i)
    for i, (x,y,z,r,n) in enumerate([(-5.65,10.8,1.2,1.4,7), (4.3,17.2,1.6,1.32,6),
                                    (-7.11,25.96,2.14,1.56,8), (-6.4,32.08,2.4,2.13,11),
                                    (13.55,13.48,1.6,1.6,8), (2.21,30.5,2.68,1.85,8)]):
        yield brush(meshes,'currant',(x,y,z),1228+i,count=n,radius=r,spacing=.56,
                    exclude=[(x,y,.5),(-3.34,10.448,1.0),(-5.5,27.9,.87)])
    for i,(x,y,z) in enumerate([(-3.9,12.65,1.15),(2.05,13.8,1.35),(4.0,18.86,1.76),
                                 (-1.5,22.1,1.76),(-8.75,28.85,2.18),(13.4,20.34,2.15)]):
        yield brush(meshes,'phlox' if i%2 else 'poppy',(x,y,z),811+i,count=12,radius=1.08,spacing=.24)


def verify_survey(work):
    """Check the GIS clearances independently of the editor raycasts. Requires NumPy."""
    import numpy as np
    from SourceArt.Juniper.Habitat import Survey
    survey = Survey()
    doc = read(work/'authoring/Nursery.json')['CedarHeights']
    points = doc['placement']
    y,x,z = np.asarray([p['transform']['location'] for p in points]).T
    height, slope, _, clearance, _ = survey.cover(x,y)
    count = doc['trunkColliders']  # tree strokes precede the border plants
    result = dict(count=len(points),trees=count,clearanceMeters=float(min(clearance)),
                  treeClearanceMeters=float(min(clearance[:count])),peakSlope=float(max(slope)),
                  groundMismatchMeters=float(max(abs(z-height))))
    if (count!=9 or min(clearance)<.3 or min(clearance[:count])<1. or
            result['groundMismatchMeters']>.001):
        raise ValueError(result)
    write_json(work/'authoring/survey.json', result)
    return result


def author(tools, work):
    build = TownBuild(tools,work,work)
    if build.root.resolve() == SAMPLE or build.root.is_symlink():
        raise ValueError('Use a private editing project')
    content = build.root / 'Content'
    assets = {a['AssetPath']:a['Key'] for file in (content/'Imported').glob('*/import.antimport.json')
              for a in read(file)['Assets'] if a['Type']=='StaticMesh'}
    meshes = {v:k for k,v in assets.items() if v.startswith('mesh:nursery.')}
    if len(meshes)!=15:
        raise ValueError('Missing Nursery meshes')
    report = {}
    for name in ('Startup','CedarHeights'):
        path = content / 'Scenes' / (name+'.antscene')
        logical = 'asset://Game/Scenes/'+path.name
        before = read(path)
        if any(c['Type']=='FoliageComponent' for c in components(before).values()):
            raise ValueError('Use the M41 project as input for '+name)
        def edit(label, commands):
            batch = work / 'commands' / (label+'.json')
            write_json(batch, dict(version=1, commands=[dict(op='open', path=logical), *commands]))
            return build.invoke(label,[tools_in(tools,'AntEditor'),'--project',build.project,'--scene-commands',batch],True)['results']

        results = dict(original=digest(path))
        ids = []
        if name=='Startup':
            ids = migrate(path, assets, True)
            edit('OneAlderAndPlanter',[dict(op='save')])
            if not all(components(read(path))[key]['Type']=='FoliageComponent' for key in ids):
                raise ValueError('Pilot failed to survive reopening')
            results['pilot']=ids.copy()
        ids.extend(migrate(path,assets,False))
        strokes = list(layout(name,meshes))
        changed = edit('Plant'+name,[dict(op='paint-foliage',stroke=b) for b in strokes]+[dict(op='save')])
        trees = Scene()
        points = []
        for stroke, log in zip(strokes,changed[1:]):
            rows = log['placements']
            if len(rows)!=stroke['count']:
                raise ValueError('Stroke failed to fill requested locations')
            points.extend(rows)
            if stroke['species']<=2:
                for p in rows:
                    trees.box(p['id'],(0,0,1.13),(.27,.27,2.36))
        if trees.commands:
            edit('Trunks'+name,[*trees.commands,dict(op='save')])
        edit('Reopen'+name,[dict(op='status')])
        after = read(path)
        old, new = components(before), components(after)
        if before['SceneId']!=after['SceneId'] or not old.keys()<=new.keys():
            raise ValueError('Scene identities changed')
        for key in ids:
            a,b = old[key],new[key]
            fields = {item['Name']:item['Value'] for item in b['Properties']}
            if (b['Type']!='FoliageComponent' or (a['Owner'],a['Parent'])!=(b['Owner'],b['Parent']) or
                    any(fields[item['Name']]!=item['Value'] for item in a['Properties'])):
                raise ValueError(('plant transform or mesh changed',key))
        if sum(c['Type']=='FoliageComponent' for c in new.values())!=len(ids)+len(points)*3:
            raise ValueError('Incomplete plant scene')
        results.update(output=digest(path), migrated=len(ids), added=len(points), layers=3*len(points),
                       trunkColliders=len(trees.commands)//4, placement=points)
        report[name]=results
        print(name, len(ids),len(points),flush=True)
    write_json(work/'authoring/Nursery.json',report)


if __name__=='__main__':
    author(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:]))
