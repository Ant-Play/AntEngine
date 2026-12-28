"""Author the lunch counter optics without moving any actor or resetting component order."""
from pathlib import Path
import json

DETAIL = {
    'bakery':(2.739,16.287,1.649,2.49,2.75,1.59),
    'fountain':(5.468,16.346,1.684,2.38,2.81,1.64)
}


def fit(project):
    cfg=project/'Config/Rendering.json'
    config=json.loads(cfg.read_bytes())
    rooms=config['InteriorReflectionBoxes']
    if len(rooms)==2:
        rooms.extend(list(row) for row in DETAIL.values())
    if len(rooms)!=4 or rooms[2:]!=[list(row) for row in DETAIL.values()]:
        raise ValueError('Unknown reflection layout')
    cfg.write_text(json.dumps(config,indent=2)+'\n',encoding='utf8')
    scene=project/'Content/Scenes/DinerInterior.antscene'
    original=scene.read_text(encoding='utf8')
    parsed=json.loads(original)
    owner=next(a for a in parsed['Actors'] if a['Label']=='Redbird counter and dining room')
    modified=0
    text=original
    for c in owner['Components']:
        if c['Type']!='SpotLightComponent':
            continue
        values={p['Name']:p for p in c['Properties']}
        if values['RelativeTransform']['Value']['Matrix'][13]<4.:
            continue
        idx=text.index('"'+c['Id']+'"')
        start=text.rindex('\n        {',0,idx)+9
        old,end=json.JSONDecoder().raw_decode(text,start)
        assert old==c
        values['SourceRadius']['Value']=.069
        if 'SourceLength' not in values:
            c['Properties'].append(dict(Name='SourceLength',Type='Float',Value=1.83))
        else:
            values['SourceLength']['Value']=1.83
        text=text[:start]+json.dumps(c,indent=2).replace('\n','\n        ')+text[end:]
        modified+=1
    if modified!=3 or json.loads(text)!=parsed:
        raise ValueError('Unexpected shelf layout')
    scene.write_text(text,encoding='utf8',newline='\n')


if __name__=='__main__':
    import sys
    fit(Path(sys.argv[1]))
