"""Verify the Promenade exports and lighting, then walk two lines past the new diner counter."""
import argparse
import json
import math
from pathlib import Path
import sys

SAMPLE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SAMPLE))
from PrepareArt import digest, write_json
from TownLayout import COFFEE_STATION, ant, south_fixtures
from VerifyHarvest import audit, audit_trace
from VerifyTerrain import checkpoint_start, execute, waypoint

LIBRARIES = {'Redbird':'diner','MainStreet':'north','StreetNeighbours':'south',
             'Orpheum':'orpheum','PublicRealm':None,'Canopy':None}


def read(path):
    return json.loads(path.read_bytes())


def exports(stage):
    art = SAMPLE / 'SourceArt'
    records = read(art/'Published/manifest.json')['Assets']
    counts = read(art/'AssetInventory.json')
    refs = {r['Id']: r for r in read(stage/'Manifest.json')['Assets']}
    result = {}
    for name, page in LIBRARIES.items():
        model = records[name]
        source = SAMPLE/model['blend']
        archive = art/'Published'/model['archive']
        if (digest(source) != model['blendSHA256'] or digest(archive) != model['archiveSHA256']
                or counts[name]['glbSHA256'] != model['glbSHA256']):
            raise ValueError(f'Stale Blender export for {name}')
        pack = read(SAMPLE/'Content/Imported'/name/'import.antimport.json')
        if not any(x['File'].lower().endswith('.glb') and x['SHA256'] == model['glbSHA256']
                   for x in pack['InputDependencies']):
            raise ValueError(f'Stale import for {name}')
        seed = {x['Key']:(x['Id'],x['File']) for x in read(art/'IdentitySeeds'/(name+'.json'))['Assets']}
        manifest = {x['Key']:(x['Id'],x['File']) for x in pack['Assets']}
        # Retired slots remain reserved so a returning asset can reuse its old ID.
        if any(seed.get(key) != value for key, value in manifest.items()):
            raise ValueError(f'Stable asset identifiers lost for {name}')
        item = dict(triangles=counts[name]['triangles'], glbSHA256=model['glbSHA256'], identifiers=len(manifest))
        if page:
            ink = refs[seed['material:promenade.' + name.lower() + '.screen.print'][0]]
            atlas = refs[seed['texture:srgb:promenade.letterpress.' + page][0]]
            if atlas['Id'] not in ink['Dependencies'] or atlas['Type'] != 'Texture':
                raise ValueError(f'Missing sign or menu artwork for {name}')
            item['lettering'] = atlas['Id']
        result[name] = item
    return result


def fixtures():
    records = {}
    for name in ('Startup','DinerInterior'):
        scene = read(SAMPLE/'Content/Scenes'/(name+'.antscene'))
        components = [c for a in scene['Actors'] for c in a['Components']]
        ids = [c['Id'] for c in components]
        if len(set(ids)) != len(ids) or sorted(ids) != sorted(scene['ComponentOrder']):
            raise ValueError('Invalid component ordering in ' + name)
        records[name] = len(ids)
        spots = {}
        strips = 0
        for c in components:
            if c['Type'] == 'SpotLightComponent':
                p = {v['Name']: v['Value'] for v in c['Properties']}
                m = p['RelativeTransform']['Matrix']
                length = p.get('SourceLength', 0)
                spots[tuple(m[12:15])] = (p['SourceRadius'], length)
                if length:
                    # Display cases, the marquee and picture lights run east-west.
                    # The three tubes above the service counter run along Ant X.
                    axis = 0 if name == 'DinerInterior' and abs(m[13]) > 4 else 1
                    if abs(m[10]) > 1e-6 or abs(abs(m[8+axis]) - 1) > 1e-6:
                        raise ValueError('Strip crosses the pane at ' + str(m[12:15]))
                    strips += 1
        if strips != (18 if name == 'Startup' else 9):
            raise ValueError('Missing linear emitter on ' + name)
        if name != 'Startup':
            continue
        for light, radius, length in south_fixtures():
            r, line = spots[tuple(ant(light[0]))]
            if abs(radius-r) > 1e-5 or abs(length-line) > 1e-5:
                raise ValueError('Mismatched area source at ' + str(light[0]))
    return records


def walk(stage, work):
    gameplay = read(stage/'Game/gameplay.json')['scenes'][0]
    def probe(label, start, target):
        folder = work/label
        folder.mkdir(exist_ok=True,parents=True)
        path = folder/'route.json'
        write_json(path,dict(Version=1,Waypoints=[
            waypoint('Start in the dining room',start,Checkpoint='restore'),
            waypoint(label, target, TimeoutSeconds=3)]))
        return execute(stage,folder,path,checkpoint_start(start),gameplay,False)
    (x,y,_), (_,depth,_) = COFFEE_STATION
    side = x+14
    status, hit = probe('counter', [5.53,side,.023], [7.54,side,.023])
    stop = hit['waypoints'][-1]
    if (not status or hit['complete'] or hit['completed']!=1 or not stop['grounded']
            or not stop['lastBlocker'].startswith('Redbird counter and dining room (')
            or not math.isclose(stop['feet'][0], y-depth/2-gameplay['radius'], abs_tol=.035)):
        raise ValueError(f'Unexpected contact with the coffee station: {stop}')
    status, route = probe('aisle', [5.63,15.60,.023], [7.21,15.60,.023])
    if status or not route['complete'] or not route['waypoints'][-1]['grounded']:
        raise ValueError(f'Delivery passage obstructed: {route["waypoints"][-1]}')
    return dict(frontContact=stop['feet'], blocker=stop['lastBlocker'], aisle=route['waypoints'][-1]['feet'])


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stage',required=True,type=Path)
    p.add_argument('--work',required=True,type=Path)
    p.add_argument('--trace',action='append',type=Path,default=[])
    args=p.parse_args()
    stage=args.stage.resolve(strict=True)
    work=args.work.resolve()
    record=dict(manifest=digest(stage/'Manifest.json'),componentCount=fixtures(),
                exports=exports(stage),lights=audit(stage)['lightsByScene'],
                traces=[audit_trace(t,stage) for t in args.trace])
    record['collision']=walk(stage,work)
    write_json(work/'promenade.json',record)
    print(record['collision'],record['lights'])


if __name__=='__main__':
    main()
