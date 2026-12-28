"""Check authored contact geometry and correlate the captures with the actual staged build."""
from pathlib import Path
import json
import math
import argparse
from PrepareArt import digest, write_json


def read(f):
    return json.loads(f.read_bytes())


def check(work):
    contacts=read(work/'contacts/Nora.json')
    walk=read(work/'contacts/walk.json')
    keys=contacts['ServeTray']
    assert [v['frame'] for v in keys]==list(range(151))
    pickup=keys[:56]+keys[102:]+contacts['Idle']+contacts['Talk']+contacts['WalkInPlace']
    placed=keys[55:103]
    drift=max(math.dist(k['center'],placed[0]['center']) for k in placed)*1000
    ground=min(k['bottom'] for k in keys)
    lean=max(v for k in keys for v in k['rotationDegreesPerKey'].values())
    assert drift<.05 and 0<=ground-.849<.001 and lean<15
    assert max(read(work/'wrists.json')['residual'])<.0002
    sides={}
    for side in 'rl':
        gap=max(k[side]['mm']for k in pickup)
        within=min(k[side]['within']for k in pickup)
        clearance=min(k[side+'TableClearance']for k in placed if k[side+'TableClearance'] is not None)*1000
        clear=max(k[side]['mm']for k in placed)
        assert gap<.5 and within>=4 and clearance>=2 and clear>=50
        sides[side]=dict(maxNearestPointGapMm=gap,minVerticesWithin3mm=within,
            lowestSampleOverTableMm=clearance,releasedMm=clear)
    assert set(walk)=={'June','Nora','Tess'}
    for step in walk.values():
        assert len(step.pop('frames'))==37
        assert step['groundMm']<.5 and step['plantMm']<.5
        assert max(step['strideDriftMm'])<7 and step['pelvisStepMm']<10
    sleeves=read(work/'contacts/sleeves.json')
    assert set(sleeves)==set(contacts) and len(sleeves['ServeTray'])==31
    assert all(sum(pair)==0 for rows in sleeves.values() for pair in rows)
    return dict(bindSpace=dict(upperArmIntersections={k:dict(sum=sum(map(sum,v)),poses=len(v))for k,v in sleeves.items()},contact=sides,plantedFrames=[55,102],maxPlantedTravelMm=drift,
        tableTop=.849,bottom=ground,peakBoneDegreesPer30HzKey=lean,walk=walk))


def review(work,stage,portraits,save):
    report=check(work)
    stamp=digest(stage/'Manifest.json')
    exe=digest(stage/'AntRuntime.exe')
    results={}
    for path in sorted(portraits.glob('*/*/captures.json')):
        data=read(path)
        assert data['source']==stamp and data['player']==exe and data['peakSkinnedMotion']>0
        shots=data['shots']
        name=path.parent.name
        key=data['preset']+'/'+name
        for v in shots.values():
            assert digest(path.parent/v['file'])==v['sha256']
        if name=='service':
            assert len(shots)>=60 and shots['service-110']['clip']=='ServeTray'
        else:
            assert shots['front']['clip']=='Idle' and 'lid+0' in shots and 'three-quarter'in shots and 'passing'in shots
            assert shots['lid+0']['sha256']!=shots['front']['sha256']
        results[key]=dict(ticks=len(shots),captureIndex=digest(path),motion=data['peakSkinnedMotion'])
    assert all('afternoon/'+key in results for key in ('nora','june','tess','service'))
    people=read(work/'people.json')
    for name,item in people.items():
        assert digest(Path(__file__).parent/'SourceArt/People'/(name+'.blend'))==item['blendSha256']
        assert digest(work/'art/glb'/(name+'.glb'))==item['glbSha256']
    report.update(package=stamp,player=exe,people=people,readbacks=results,
        limits='Grip measures nearest vertices and tabletop clearance in the authored pose. '
        'Walk assumes a straight 1.05 m/s path. Separately view game blends, turning, and occlusion.')
    write_json(save,report)
    print(stamp,len(results),sum(x['ticks']for x in results.values()),'readbacks checked')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for arg in ('work','stage','portraits','report'):
        parser.add_argument('--'+arg,type=Path,required=True)
    args=parser.parse_args()
    review(args.work,args.stage,args.portraits,args.report)

