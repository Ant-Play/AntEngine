"""Adjust the two queue pendants. Keep the original IDs, enabled state and cone angles."""
from pathlib import Path
import sys,json

def apply(root):
    path=root/'Content/Scenes/Startup.antscene'
    original=path.read_text(encoding='utf8')
    scene=json.loads(original)
    text=original
    count=0
    for actor in scene['Actors']:
        if actor['Label']!='Marquee lamps and Redbird aisle pendants':continue
        for lamp in actor['Components']:
            if lamp['Type']!='SpotLightComponent':continue
            p={r['Name']:r for r in lamp['Properties']}
            if p['RelativeTransform']['Value']['Matrix'][12]<0:continue
            start=text.rindex('\n        {',0,text.index('"'+lamp['Id']+'"'))+9
            old,end=json.JSONDecoder().raw_decode(text,start)
            assert old==lamp
            p['Intensity']['Value']=6.45
            p['Color']['Value']=[1,.913,.842,1]
            p['SourceRadius']['Value']=.196
            text=text[:start]+json.dumps(lamp,indent=2).replace('\n','\n        ')+text[end:]
            count+=1
    assert count==2 and scene==json.loads(text)
    path.write_text(text,encoding='utf8',newline='\n')
def strips(root):
    from copy import deepcopy
    from uuid import UUID,uuid5
    path=root/'Content/Scenes/DinerInterior.antscene'
    original=path.read_text(encoding='utf8')
    data=json.loads(original)
    owner=next(a for a in data['Actors']if a['Label']=='Redbird counter and dining room')
    template=next(c for c in owner['Components']if c['Type']=='SpotLightComponent'
                  and any(p['Name']=='SourceLength' for p in c['Properties']))
    old=owner['Components'][-1]
    insert=data['ComponentOrder'].index(old['Id'])+1
    additions=[]
    for name,u,v,z,c,intensity,reach,radius,length in (
        ('west',.434,-2.347,2.39,[.883,.947,1],7.9,4.61,.205,1.404),
        ('east',.434,2.347,2.39,[.883,.947,1],5.72,4.53,.205,1.404),
        ('slate',7.414,-1.764,2.738,[1,.816,.597],1.034,2.1,.092,2.278)):
        lamp=deepcopy(template)
        lamp['Id']=str(uuid5(UUID(owner['Id']),'redbird/valance/'+name))
        if lamp['Id']in data['ComponentOrder']:raise ValueError('Already fitted valance')
        lamp['SiblingOrder']=old['SiblingOrder']+1+len(additions)
        p={r['Name']:r for r in lamp['Properties']}
        p['RelativeTransform']['Value']['Matrix'][12:15]=[u,v,z]
        p['Intensity']['Value']=intensity
        p['Range']['Value']=reach
        p['Color']['Value']=c+[1]
        p['SourceRadius']['Value']=radius
        p['SourceLength']['Value']=length
        additions.append(lamp)
    owner['Components'].extend(additions)
    data['ComponentOrder'][insert:insert]=[a['Id'] for a in additions]
    # Preserve the serialized text of every pre-existing component.
    last=original.index('"'+old['Id']+'"')
    at=original.rindex('\n        {',0,last)+9
    obj,end=json.JSONDecoder().raw_decode(original,at)
    assert obj==old
    text=original[:end]+''.join(',\n        '+json.dumps(a,indent=2).replace('\n','\n        ')for a in additions)+original[end:]
    h=text.index('"'+old['Id']+'"',text.index('"ComponentOrder"'))+len(old['Id'])+2
    text=text[:h]+''.join(',\n    "'+a['Id']+'"'for a in additions)+text[h:]
    assert json.loads(text)==data
    path.write_text(text,encoding='utf8',newline='\n')
if __name__=='__main__':
    apply(Path(sys.argv[1]))
    strips(Path(sys.argv[1]))
