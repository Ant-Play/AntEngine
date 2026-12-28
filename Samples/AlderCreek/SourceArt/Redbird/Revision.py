"""Compare motion payloads by joint name, not by glTF node order or new material IDs."""
from pathlib import Path
import hashlib,struct,json,gzip,sys
sample=Path(__file__).resolve().parents[2]

def read(path):return json.loads(path.read_bytes())
def sha(data):return hashlib.sha256(data).hexdigest()
def digest(path):
    with path.open('rb')as f:return hashlib.file_digest(f,'sha256').hexdigest()

def skeleton(data):
    magic,version,size,n,kind=struct.unpack_from('<4sIII4s',data)
    assert magic==b'glTF' and size==len(data) and version==2 and kind==b'JSON'
    doc=json.loads(data[20:20+n])
    head=28+n
    def payload(index):
        a=doc['accessors'][index]
        v=doc['bufferViews'][a['bufferView']]
        assert a['componentType']==5126 and v['buffer']==0
        width=4*dict(SCALAR=1,VEC3=3,VEC4=4,MAT4=16)[a['type']]
        stride=v.get('byteStride',width)
        start=head+v.get('byteOffset',0)+a.get('byteOffset',0)
        return sha(b''.join(data[k:k+width] for k in range(start,start+a['count']*stride,stride)))
    nodes=doc['nodes']
    clips={}
    for anim in doc['animations']:
        bands=[]
        for channel in anim['channels']:
            t=channel['target']
            track=anim['samplers'][channel['sampler']]
            bands.append((nodes[t['node']]['name'],t['path'],track.get('interpolation','LINEAR'),
                          payload(track['input']),payload(track['output'])))
        clips[anim['name']]=dict(channels=len(bands),sha256=sha(json.dumps(sorted(bands)).encode()))
    assert len(doc['skins'])==1 and len(clips)==len(doc['animations'])
    skin=doc['skins'][0]
    return dict(joints=[nodes[k]['name'] for k in skin['joints']],bind=payload(skin['inverseBindMatrices']),clips=clips)

def compare(root):
    base=root/'base'
    names=('Nora','Harvest','FountainGoods','Dressing','Redbird')
    old=read(base/'SourceArt/Published/manifest.json')['Assets']['Nora']
    archive=sample/'SourceArt/Published'/old['archive']
    if not archive.exists():archive=base/'SourceArt/Published'/old['archive']
    assert digest(archive)==old['archiveSHA256']
    raw=gzip.decompress(archive.read_bytes())
    assert sha(raw)==old['glbSHA256']
    before=skeleton(raw)
    after=skeleton((root/'exchange/glb/Nora.glb').read_bytes())
    assert before==after,'Rig, joint order, rest matrices or keyframe payloads changed'
    assert len(after['joints'])==63 and set(after['clips'])=={'Idle','WalkInPlace','ServeTray','Talk'}
    group={}
    def meshes(package):
        return {k['Key']:[k['Id'],k['AssetPath']] for k in read(package/'import.antimport.json')['Assets'] if k['Type']=='StaticMesh'}
    inv=read(base/'SourceArt/AssetInventory.json')
    sizes=read(root/'sizes.json')
    for name in names:
        path=Path('Content/Imported')/name
        ref=meshes(base/path)
        assert meshes(root/'Project'/path)==ref and ref
        assert sizes[name]['glbSHA256']==digest(root/'exchange/glb'/(name+'.glb'))
        group[name]=dict(meshes=len(ref),before=inv[name]['triangles'],after=sizes[name]['triangles'],
                         source=digest(root/'built'/(name+'.blend')),glb=sizes[name]['glbSHA256'])
    lights=0
    for area in ('DinerInterior','Startup'):
        path=Path('Content/Scenes')/(area+'.antscene')
        first=read(base/path)
        last=read(root/'Project'/path)
        assert [a['Id']for a in first['Actors']]==[a['Id']for a in last['Actors']]
        for a,b in zip(first['Actors'],last['Actors']):
            prior={c['Id']:c for c in a['Components']}
            now={c['Id']:c for c in b['Components']}
            assert prior.keys()<=now.keys()
            for key in now:
                if now[key]!=prior.get(key):
                    assert now[key]['Type']=='SpotLightComponent'
                    lights+=1
        assert [c for c in last['ComponentOrder'] if c in first['ComponentOrder']]==first['ComponentOrder']
    assert lights==5
    materials=[]
    for path in (root/'Project/Content/Imported/Nora').glob('*.antmat'):
        text=path.read_text()
        if 'PortraitResponse ='in text:
            assert text.startswith('AntMaterial 14\n')
            materials.append(path.name)
    assert len(materials)==7
    doc=dict(motion=after,assets=group,lightChanges=lights,profileMaterials=sorted(materials))
    out=root/'checked/revision.json'
    out.write_text(json.dumps(doc,indent=2),encoding='utf8')
    print(len(after['joints']),'joints,',sum(k['channels']for k in after['clips'].values()),
          'identical animation channels,',sum(k['meshes']for k in group.values()),'stable mesh references')
if __name__=='__main__':compare(Path(sys.argv[1]))
