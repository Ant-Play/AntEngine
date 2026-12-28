"""Validate the exported Nora character and a fully cooked build independently."""
from pathlib import Path
import sys,json,struct,gzip
here=Path(__file__).resolve().parent
sample=here.parents[1]
sys.path[:0]=[str(here.parent/'Redbird'),str(sample)]
from Revision import digest,skeleton,sha,read
from PrepareArt import write_json

def compare(root, *, expected_masks=('Nora champagne','Nora flax')):
    ref=root/'base'
    rec=read(ref/'SourceArt/Published/manifest.json')['Assets']['Nora']
    before=sample/'SourceArt/Published'/rec['archive']
    assert digest(before)==rec['archiveSHA256']
    prior=gzip.decompress(before.read_bytes())
    assert sha(prior)==rec['glbSHA256']
    after=root/'exchange/glb/Nora.glb'
    raw=after.read_bytes()
    info=read(root/'sizes.json')['Nora']
    assert info['glbSHA256']==sha(raw)
    old=skeleton(prior)
    assert skeleton(raw)==old, 'Animation channels, joint registration or bind matrices changed'
    assert len(old['joints'])==63 and set(old['clips'])=={'Idle','Talk','WalkInPlace','ServeTray'}
    n=struct.unpack_from('<I',raw,12)[0]
    gltf=json.loads(raw[20:20+n])
    material={m['name']:m for m in gltf['materials']}
    stats=read(root/'layers/ambient.json')
    matched={}
    for name in stats['materials']:
        a=material[name]
        ao=a['occlusionTexture']['index']
        assert ao==a['pbrMetallicRoughness']['metallicRoughnessTexture']['index'],name
        matched[name]=ao
    masked=[m['name']for m in material.values()if m.get('alphaMode')=='MASK']
    assert sorted(masked)==sorted(expected_masks)
    path='Content/Imported/Nora/import.antimport.json'
    def mesh(path):
        return [(k['Id'],k['Key'],k['AssetPath'])for k in read(path)['Assets']if k['Type']=='StaticMesh']
    assert len(mesh(ref/path))==1 and mesh(ref/path)==mesh(root/'Project'/path)
    for file in ('Startup.antscene','DinerInterior.antscene'):
        rel='Content/Scenes/'+file
        assert digest(ref/rel)==digest(sample/rel)==digest(root/'Project'/rel)
    result=dict(joints=len(old['joints']),clips=old['clips'],materialOcclusion=matched,masked=masked,
                mesh=mesh(ref/path)[0],triangles=info['triangles'],sections=info['meshNodes'][0]['sections'],
                guide=digest(here.parent/'Redbird/NoraGuide.png'),reference=rec['glbSHA256'],
                current=info['glbSHA256'],artist=digest(root/'built/Nora.blend'),samples=stats['hemisphereRays'])
    write_json(root/'checked/identity.json',result)
    print(result['triangles'],'triangles',len(matched),'occlusion maps',sum(c['channels']for c in old['clips'].values()),'unchanged channels')

def stage(root,kit, *, reference='R19', compiled_shader=None):
    previous=root.parent/reference.lower()/'delivery'/kit.name
    def table(path):return {a['LogicalPath']:a['File']['Sha256']for a in read(path/'Manifest.json')['Assets']}
    old=table(previous);new=table(kit)
    delta=sorted(p for p in old.keys()|new.keys() if old.get(p)!=new.get(p))
    assert delta and all(p.startswith('asset://Game/Imported/Nora/')for p in delta),delta[:20]
    for rel in ('AntRuntime.exe','Game/AlderCreek.Game.dll','Game/rendering.json'):
        assert digest(previous/rel)==digest(kit/rel),rel
    shader='Shaders/AntBuiltin.ashlib'
    expected=compiled_shader if compiled_shader is not None else previous/shader
    assert digest(expected)==digest(kit/shader),shader
    from CheckRedbird import inspect
    out=inspect(kit)
    out['changedFrom'+reference]=delta
    write_json(root/'checked'/(kit.name+'-assets.json'),out)
    print(kit.name,len(delta),'changed logical paths, confined to Nora')
if __name__=='__main__':
    work=Path(sys.argv[1]).resolve()
    compare(work)
    for k in sys.argv[2:]:stage(work,Path(k).resolve())
