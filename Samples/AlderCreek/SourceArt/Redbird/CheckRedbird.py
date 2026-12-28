"""Check the installed Redbird authored sources, cooked material graph and scene references."""
from pathlib import Path
import argparse,re,json,sys
from Revision import read,digest,sample

def inspect(stage):
    inv=read(sample/'SourceArt/AssetInventory.json')
    native=read(sample/'SourceArt/Published/manifest.json')['Assets']
    manifest=read(stage/'Manifest.json')
    assets={a['LogicalPath']:a for a in manifest['Assets']}
    def file_for(path):
        info=assets[path]['File']
        target=stage/info['Path']
        if digest(target)!=info['Sha256']:raise ValueError('Changed runtime data '+path)
        return target
    scenes=[read(file_for('asset://Game/Scenes/'+a+'.antscene'))for a in ('DinerInterior','Startup')]
    refs={p['Value']for scene in scenes for actor in scene['Actors']for component in actor['Components']
        for p in component['Properties'] if p['Type']=='AssetReference' and isinstance(p['Value'],str)}
    check={
        'Nora':['Nora facial-skin','Nora fjord-blue','Nora butterscotch','Nora wheat','Nora honey',
            'Nora shadow-gold','Nora juniper-poplin','Apricot complexion'],
        'Harvest':['Soda Buckwheat cakes'],
        'Redbird':['Soda Cardinal channel quilt','Soda Custard channel quilt','Soda Almond boomerang laminate','Redbird lunch printing'],
        'Dressing':['Redbird lunch printing'],
        'FountainGoods':[]
    }
    # The R20 look uses a new material set but retains the same actor and mesh.
    currentLook='Nora porcelain' in inv['Nora']['materials']
    if currentLook:
        check['Nora']=['Nora porcelain','Nora lake','Nora sandstone','Nora toffee','Nora sunlit',
                       'Nora flax','Nora champagne','Nora bottle-green','Apricot complexion']
    if 'Nora roast' in inv['Nora']['materials']:
        check['Nora']=['Nora porcelain','Nora lake','Nora roast','Nora chestnut','Nora cocoa',
                       'Nora gossamer','Nora caramel','Nora bottle-green','Apricot complexion']
    profiles={}
    counts={}
    for group,names in check.items():
        source=native[group]
        assert digest(sample/source['blend'])==source['blendSHA256']
        assert digest(sample/'SourceArt/Published'/source['archive'])==source['archiveSHA256']
        assert inv[group]['glbSHA256']==source['glbSHA256']
        allrows=read(sample/'Content/Imported'/group/'import.antimport.json')['Assets']
        mats={r['DisplayName']:r for r in allrows if r['Type']=='Material'}
        for name in names:
            r=mats[name]
            assert r['Id']==assets[r['AssetPath']]['Id']
            data=file_for(r['AssetPath']).read_text(encoding='utf8')
            fields={k:v for line in data.splitlines() if ' = 'in line for k,v in [line.split(' = ',1)]}
            maps=re.findall(r'^(AlbedoTexture|NormalTexture|OrmTexture) = AssetRef\(Id=([^,]+), Path=([^,]+),',data,re.M)
            if name!='Apricot complexion':
                assert len(maps)==(1 if name=='Redbird lunch printing' else 3),name
            for role,uid,path in maps:
                assert uid==assets[path]['Id']
                file_for(path)
            if group=='Nora' and name not in ('Nora juniper-poplin','Nora bottle-green'):
                assert data.startswith('AntMaterial 14\n')
                response=float(fields['PortraitResponse'])
                assert 0<response<=1
                if name in ('Nora facial-skin','Nora porcelain','Apricot complexion'):
                    prop='DiffuseWrap'
                elif name in ('Nora fjord-blue','Nora lake'):
                    prop='IrisDepth'
                else:
                    prop='FiberAnisotropy'
                if name in ('Nora flax','Nora champagne','Nora gossamer','Nora caramel'):
                    assert fields['AlphaMode']=='MASK' and 0<float(fields['AlphaCutoff'])<1
                    assert fields['DoubleSided']=='true'
                assert 0<float(fields[prop])<=1
                profiles[name]=[prop,response]
        meshes=[r for r in allrows if r['Type']=='StaticMesh'and
                r['Key'].startswith(('mesh:alder-creek.people.nora.', 'mesh:redbird.','mesh:room.redbird.',
                                     'mesh:harvest.cafe.','mesh:silver.counter.'))]
        assert meshes
        for r in meshes:
            path=r['AssetPath']
            assert path in refs and assets[path]['Id']==r['Id'],(r['Key'],path)
            file_for(path)
        counts[group]=dict(triangles=inv[group]['triangles'],referenced=[r['Key']for r in meshes])
    assert len(profiles)==(8 if currentLook else 7) and len(inv['Nora']['skins'])==1 and inv['Nora']['skins'][0]['joints']==63
    return dict(manifest=digest(stage/'Manifest.json'),materials=profiles,groups=counts)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('stage',type=Path)
    parser.add_argument('output',type=Path)
    opt=parser.parse_args()
    result=inspect(opt.stage.resolve(strict=True))
    opt.output.write_text(json.dumps(result,indent=2),encoding='utf8')
    print('Verified',result['manifest'])
