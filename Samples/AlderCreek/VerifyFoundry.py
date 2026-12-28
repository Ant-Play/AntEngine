"""Cross-check the cooked street, its source identities, all five new paving groups and the car's clearance."""
from pathlib import Path
from collections import Counter
import argparse,json,math,sys

from PrepareArt import SAMPLE,ASSETS,digest,write_json
from StreetPaving import surfaces
from VerifyDensity import verify as geometry
sys.path.insert(0,str(SAMPLE/'SourceArt/Foundry'))
from Assembly import get
from Track import CENTRE,GAUGE,RADIUS,AXLE,TOP,POLES,SPAN,support


def read(path):
    return json.loads(path.read_bytes())


def mesh_paths(art,group):
    seeds=read(art/'IdentitySeeds'/(group+'.json'))['Assets']
    active={r['antId'] for r in read(art/'AssetInventory.json')[group]['meshNodes']}
    paths={t['Key'][5:]:'asset://Game/Imported/'+group+'/'+t['File']
           for t in seeds if t['Type']=='StaticMesh' and t['Key'][5:]in active}
    if paths.keys()!=active:raise ValueError('Unregistered mesh in '+group)
    return paths


def verify(stage):
    art=SAMPLE/'SourceArt'
    manifest=read(stage/'Manifest.json')
    files={x['LogicalPath']:x for x in manifest['Assets']}
    start=files['asset://Game/Scenes/Startup.antscene']['File']
    assert digest(stage/start['Path'])==start['Sha256']
    doc=read(stage/start['Path'])
    actors={a['Label']:a for a in doc['Actors']}
    assert Counter(doc['ComponentOrder'])==Counter(c['Id']for a in doc['Actors']for c in a['Components'])
    assert len(set(doc['ComponentOrder']))==len(doc['ComponentOrder'])
    native=read(art/'Published/manifest.json')['Assets']
    street=mesh_paths(art,'Foundry')
    texture_sets=read(art/'Foundry/PavingSources.json')['sets']
    checks={}
    for n in ('Jean','Iris','Foundry','PublicRealm','Macadam','ChipSeal','RoadMend','BroomFinish','Terrazzo'):
        rec=native[n]
        assert digest(art/ASSETS[n]/(n+'.blend'))==rec['blendSHA256']
        assert digest(art/'Published'/rec['archive'])==rec['archiveSHA256']
        checks[n]=dict(blend=rec['blendSHA256'],source=rec['glbSHA256'])
    expected=Counter(street.values())
    expected[street['foundry.car.bogie']]+=1
    labels={'Alder Creek Electric 7','Foundry Row and Cedar House'}
    placements=Counter()
    for label in labels:
        for c in actors[label]['Components']:
            if c['Type']=='StaticMeshComponent':
                path=get(c,'StaticMesh')
                assert get(c,'Active')and path in files and c['Owner']==actors[label]['Id']
                placements[path]+=1
    assert placements==expected
    car=actors['Alder Creek Electric 7']
    parts={c['Id']:c for c in car['Components']}
    cfg={get(c,'FieldId'):get(c,'Value')for c in parts.values()if c['Type'].startswith('Managed')and c['Type'].endswith('Field')}
    assert cfg['front']!=cfg['rear'] and math.isclose(cfg['radius'],RADIUS,abs_tol=1e-6)
    origin=get(parts[car['RootComponent']],'RelativeTransform')['Matrix'][12:15]
    assert math.isclose(origin[0],CENTRE,abs_tol=1e-5)and math.isclose(origin[2],TOP,abs_tol=1e-5)
    for field,axle in (('front',-AXLE),('rear',AXLE)):
        part=parts[cfg[field]]
        assert get(part,'StaticMesh')==street['foundry.car.bogie']
        offset=get(part,'RelativeTransform')['Matrix'][12:15]
        assert math.dist(offset,[0,axle,RADIUS])<1.e-5 and part['Parent']==car['RootComponent']
    body,=(c for c in parts.values()if c['Type']=='BoxColliderComponent')
    half_width,half_length,_=get(body,'HalfExtents')
    assert get(body,'Kind')==1 and half_length>=3.2 and half_width>=.96
    occupied=[]
    for c in actors['Market Row and valley approaches']['Components']:
        if c['Type']!='BoxColliderComponent' or get(c,'Kind')!=1:continue
        pos=get(c,'Center')
        if not -25.<pos[1]<35. or not -10.1<pos[0]<-2.8:continue
        if .35<pos[2]<.73 and get(c,'HalfExtents')[1]>1.75:
            occupied.append(abs(pos[0]-CENTRE)-get(c,'HalfExtents')[0]-half_width)
    assert len(occupied)>=5 and min(occupied)>.12,occupied
    street_boxes=[get(c,'Center')for c in actors['Foundry Row and Cedar House']['Components']if c['Type']=='BoxColliderComponent']
    for i,x in enumerate(POLES):
        if i!=SPAN:assert any(math.dist([support(i),x],v[:2])<.001 for v in street_boxes)
    people={}
    for n in ('Jean','Iris'):
        actor=actors[n+' along the shopfronts']
        mesh,=(c for c in actor['Components']if c['Type']=='StaticMeshComponent')
        assert get(mesh,'StaticMesh')in files and get(mesh,'StaticMesh')in mesh_paths(art,n).values()
        people[n]=dict(actor=actor['Id'],asset=get(mesh,'StaticMesh'))
    density=geometry(stage)
    units=[r for k,r in density['newVirtualAssets'].items()if k.startswith('alder.pavement.')]
    repeated=sum(t['instances']*t['full']for t in units)
    assert sum(t['instances']for t in units)==len(list(surfaces()))
    return dict(player=digest(stage/'AntRuntime.exe'),stage=digest(stage/'Manifest.json'),assets=len(files),
            sources=checks,scans=texture_sets,groups=len(street),meshes=sum(placements.values()),
            car=dict(id=car['Id'],minParkedClearanceM=min(occupied),gaugeM=GAUGE,axles=cfg,
                     railHeadM=TOP,linePosts=len(street_boxes)),pedestrians=people,
            pavingAndGables=repeated,otherPlacements=density['placedTriangles']-repeated,density=density)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--report',type=Path,required=True)
    options=parser.parse_args()
    result=verify(options.stage.resolve())
    write_json(options.report.resolve(),result)
    print('Foundry',result['groups'],result['car']['minParkedClearanceM'],result['stage'])

