"""Check height, per-plant batch coverage, and collision on actual Alder Walk terrain."""
from pathlib import Path
import argparse,math,json
from PrepareArt import SAMPLE,digest,write_json
from VerifyTerrain import execute,waypoint,checkpoint_start,CEDAR_SCENE
from SourceArt.Juniper.Habitat import Survey


def read(path):return json.loads(path.read_bytes())


def verify_source(block):
    index=read(SAMPLE/'SourceArt/AssetInventory.json')
    cover=read(block/'trees.json')['cover']
    canopy={m['antId']:m['triangles']for m in index['Canopy']['meshNodes']}
    cells=read(block/'cells.json')
    assert sum(r['triangles']for r in cells)==sum(canopy[c['id']]for r in cells for c in r['cells'])
    for r in cells:
        assert sum(c['triangles']for c in r['cells'])==r['triangles']
        assert all(c['triangles']==canopy[c['id']]for c in r['cells'])
        assert all(max(c['size'][:2])<max(r['extent'][:2]) for c in r['cells'])
    survey=Survey()
    records=read(block/'trees.json')['trees']
    assert len(records)==len(survey.layout['collision']['trunks'])
    stats={}
    for rec in records:
        x,y,z=rec['at']
        assert abs(survey.surface(x,y)-z)<.0005
        stats[rec['kind']]=stats.get(rec['kind'],0)+1
    assert min(stats.values())>=1
    assert cover['short']<cover['tall'] and cover['clearance']>.24
    errors=[abs(survey.surface(x,y)-z)for x,y,z,*_ in cover['anchors']]
    assert max(errors)<.0005
    return dict(trees=stats,cover={k:v for k,v in cover.items()if k!='anchors'},sampledHeights=len(errors),
        maxAnchorErrorMm=max(errors)*1000,canopyTriangles=sum(canopy.values()),groves=len(cells),
        cells=sum(len(r['cells'])for r in cells),maxExtent=max(max(c['size'][:2])for r in cells for c in r['cells']))


def probe(stage,work,block,indices):
    work.mkdir(parents=True,exist_ok=False)
    result=verify_source(block)
    gameplay=read(stage/'Game/gameplay.json')['scenes'][0]
    region=next(r for r in read(stage/'Game/regions.json')['Regions'] if r['Scene']==CEDAR_SCENE)
    ox,oy,oz=region['Origin']
    manifest=read(stage/'Manifest.json')
    entry=next(a for a in manifest['Assets'] if a['LogicalPath']==CEDAR_SCENE)
    district=read(stage/entry['File']['Path'])
    owner=next(a for a in district['Actors']if a['Label']=='Cedar Heights and the rooftop overlook')
    boxes=[{p['Name']:p['Value']for p in c['Properties']}for c in owner['Components']if c['Type']=='BoxColliderComponent']
    survey=Survey()
    plants=survey.layout['collision']['trunks']
    for i,plant in enumerate(plants):
        x,y,z=plant['at']
        expected=[y,x,z+1.06];half=[plant['diameter']/2]*2+[1.34]
        assert sum(math.dist(expected,p['Center'])<1e-5 and math.dist(half,p['HalfExtents'])<1e-5 for p in boxes)==1,i
    result['package']=digest(stage/'Manifest.json');result['contacts']={}
    for i in indices:
        plant=plants[i];x,y,z=plant['at']
        dy=-1.03 if i not in (7,12) else 1.03
        feet=[ox+y+dy,oy+x,oz+survey.surface(x,y+dy)]
        directory=work/('tree'+str(i));directory.mkdir()
        route=directory/'path.json'
        write_json(route,dict(Version=1,Waypoints=[
            waypoint('Load the tree and stand on the bank',feet,Checkpoint='restore',region=True),
            waypoint('Walk directly into the trunk',[ox+y,oy+x,oz+z],region=True,TimeoutSeconds=2)]))
        code,log=execute(stage,directory,route,checkpoint_start(feet),gameplay,False)
        stop=log['waypoints'][-1]
        gap=abs(stop['feet'][0]-ox-y)-plant['diameter']*.5
        if code==0 or log['complete'] or log['completed']!=1 or not stop['grounded'] or not (
            stop['lastBlocker'].startswith(owner['Label']+' (') and abs(gap-gameplay['radius'])<.038):
            raise RuntimeError((i,log['error'],gap,stop))
        result['contacts'][str(i)]=dict(kind=plant['species'],feet=stop['feet'],trunkClearance=gap,grounded=True)
        print('Tree contact',i,round(gap,4),flush=True)
    write_json(work/'receipt.json',result)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ('stage','work','block'):parser.add_argument('--'+key,type=Path,required=True)
    parser.add_argument('--indices',type=int,nargs='+',default=[0,1,6,8,11])
    args=parser.parse_args()
    probe(args.stage.resolve(),args.work.resolve(),args.block.resolve(),args.indices)

