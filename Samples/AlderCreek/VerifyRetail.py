"""Measure virtual geometry, texture density and coverage on a staged shopping street."""
import argparse,gzip,hashlib,json,math,struct
from pathlib import Path
from TownLayout import route_key
from PrepareArt import PUBLISHED,digest,environment,run,write_json
from VerifyTown import path_for,ppm,save_png,runtime_result

VIEWS={
    # Same restaurant camera and clockwise loop for both settings.
    'frontage':((1.67,-9.12,1.57),(-.49,.2,1.62),54),
    'door':((-.03,-2.628,1.59),(-.421,.54,1.261),57),
    'stamps':((.263,.83,1.57),(-.879,2.441,1.245),49),
    'display':((-1.58,1.411,1.53),(-2.481,.231,1.402),60),
    'bakery':((-1.981,1.266,1.525),(-.265,2.92,1.495),63),
    'pavement':((.117,1.677,1.589),(-.424,.934,.025),59),
    'foundry':((-2.079,-2.773,1.28),(-2.898,-1.59,.64),51),
    'truck':((15.213,-6.654,1.461),(18.115,-8.851,.741),49),
    'tailgate':((15.196,-9.424,1.71),(16.935,-8.808,.766),56),
    'farm':((31.59,-2.391,1.659),(29.249,-4.19,.884),53),
    'yellow':((-16.112,-6.029,1.208),(-12.401,-4.17,.733),49),
    'claret':((-20.441,-6.617,1.209),(-20.021,-8.984,.836),54),
    'tickets':((.283,-12.23,1.641),(.029,-13.536,1.568),61),
    'matinee':((-2.625,-14.528,1.576),(-.264,-14.006,1.49),51),
    'diner':((14.966,3.16,1.57),(17.271,4.06,1.344),54),
    'cherry':((16.346,3.42,1.501),(17.241,3.791,1.221),44),
    'inside':((16.003,5.267,1.64),(14.379,.62,1.547),52),
    'near':((.965,-2.546,1.31),(.491,-4.069,.732),52),
    'far':((4.983,-11.76,1.564),(.491,-4.069,.732),52),
}


def read(p):return json.loads(p.read_bytes())


def check_tiles(stage):
    # Use exported UV gradients and encoded PNG dimensions, not a configured
    # "target density". The counter top and glass case have independent UVs.
    item=read(PUBLISHED/'manifest.json')['Assets']['ShopGoods']
    with gzip.open(PUBLISHED/item['archive'],'rb')as f:blob=f.read()
    assert hashlib.sha256(blob).hexdigest()==item['glbSHA256']
    length=struct.unpack_from('<I',blob,12)[0]
    doc=json.loads(blob[20:20+length]);data=memoryview(blob)[28+length:]
    def chunk(index):
        o=doc['bufferViews'][index]
        return data[o.get('byteOffset',0):][:o['byteLength']]
    def vec(index,n):
        a=doc['accessors'][index]
        assert a['componentType']==5126 and a['count']==4
        return list(struct.iter_unpack('<'+'f'*n,chunk(a['bufferView'])[a.get('byteOffset',0):][:16*n]))
    mid,m=next((i,m)for i,m in enumerate(doc['materials'])if m.get('extras',{}).get('antId')==
        'alder.material.porcelain.-.pieced.marigold.and.jade')
    pbr=m['pbrMetallicRoughness']
    images={}
    seeds={v['Key']:v['File']for v in read(PUBLISHED.parent/'IdentitySeeds/ShopGoods.json')['Assets']}
    cooked={a['LogicalPath']:a for a in read(stage/'Manifest.json')['Assets']}
    for it in (m['normalTexture'],pbr['baseColorTexture'],pbr['metallicRoughnessTexture']):
        im=doc['images'][doc['textures'][it['index']]['source']]
        out=struct.unpack_from('>II',chunk(im['bufferView']),16)
        assert out==(2048,2048)and im['extras']['antVirtualTexture']
        hint=im['extras']['antId']
        # The importer combines occlusion, roughness and metal into a material-owned map.
        seed='texture:orm:'+m['extras']['antId'] if it==pbr['metallicRoughnessTexture'] else hint
        ids=[f for k,f in seeds.items() if seed in k and f.endswith('.anttex')]
        assert len(ids)==1,(hint,ids)
        key='asset://Game/Imported/ShopGoods/'+ids[0]
        assert 'Virtual'in cooked[key]
        images[hint]=out
    pr,=[p for mesh in doc['meshes']for p in mesh['primitives']if p.get('material')==mid]
    pos=vec(pr['attributes']['POSITION'],3);uv=vec(pr['attributes']['TEXCOORD_0'],2)
    density=[2048*math.dist(uv[i],uv[j])/math.dist(pos[i],pos[j])for i in range(4)for j in range(i)]
    assert min(density)>1100 and max(density)/min(density)<1.001
    return dict(maps=images,source=item['glbSHA256'],texelsPerMetre=min(density))


def capture(stage,work,views,clock,enabled,frames=135,resolution='1920x1080'):
    if frames%15 or frames<45:raise ValueError('Use a multiple of the 15-frame trace interval, at least 45 frames')
    work.mkdir(parents=True,exist_ok=False)
    keys=[];ends={}
    for i,name in enumerate(views):
        eye,target,fov=VIEWS[name]
        for k in (i*frames+1,(i+1)*frames):
            keys.append(dict(route_key(k,eye,target),FovY=fov))
        ends[name]=k
    route=work/'camera.json'
    write_json(route,dict(Version=1,Keys=keys))
    options=read(stage/'Game/rendering.json');options['GeometryOcclusion']=enabled
    override=work/'options.json';write_json(override,options)
    trace=work/'timing.json'
    cmd=[stage/'AntRuntime.exe','--render-hidden','--rhi=d3d12','--wait-regions','--render-hz=60','--photo-mode',
        '--resolution='+resolution,'--lighting-preset='+clock,'--region-route='+str(route),
        '--render-overrides='+str(override),'--frames='+str(k),'--frame-capture='+str(work/'town.ppm'),
        '--capture-frames='+','.join(map(str,ends.values())),'--timings='+str(trace),'--log='+str(work/'player.log'),
        '--save='+str(work/'scratch.save.json')]
    run(cmd,work/'console.log',work,environment(work))
    result=runtime_result(work/'console.log')
    assert result['presented']==k and result['success'] and not result['additiveRegions']['failures']
    features=read(trace)['renderFeatures']
    assert all(features[v]for v in ('vg','vt','vsm','gi'))and features['geometryOcclusion']==enabled
    rows={f['frame']:f for f in features['frames']}
    assert all(not f['virtualResources']['streamFailedPages'] for f in rows.values())
    report=dict(stage=digest(stage/'Manifest.json'),route=digest(route),player=digest(stage/'AntRuntime.exe'),
        camera=resolution,preset=clock,geometryPixelError=features['geometryPixelError'],occlusion=enabled,
        histogramUpperBoundsPx=[.25,.5,1,2,4,8,16,'larger'],shots={})
    for name,tick in ends.items():
        path=path_for(work,tick,k)
        width,height,pixels=ppm(path)
        assert (width,height)==tuple(map(int,resolution.split('x')))
        save_png(work/(name+'.png'),width,height,pixels)
        f=rows[max(t for t in rows if t<=tick)];v=f['virtualResources']
        assert tick-12<=v['feedbackFrame']<=tick
        assert sum(v['geometryErrorHistogram'])==v['geometrySelectedClusters']
        assert not v['geometryHiddenClusters'] or enabled
        report['shots'][name]=dict(shot=tick,frame=f['frame'],feedback=v['feedbackFrame'],readback=digest(path),
            ordinaryTriangles=f['nonVirtualSurfaceTriangles'],selectedVG=v['geometrySelectedTriangles'],
            hiddenVG=v['geometryHiddenTriangles'],fallbackClusters=v['geometryFallbackClusters'],
            clusterErrorBounds=v['geometryErrorHistogram'],vtByMip=v['textureFeedbackPagesByMip'],
            vtMisses=v['textureMissingPages'],vtResident=v['textureResidentPages'],vgResident=v['geometryResidentPages'])
        print(name,tick,v['geometryHiddenTriangles'],v['textureMissingPages'],flush=True)
    write_json(work/'checks.json',report)
    return report


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage',type=Path,required=True)
    parser.add_argument('--work',type=Path,required=True)
    parser.add_argument('--views',nargs='+',choices=VIEWS.keys(),default=list(VIEWS))
    parser.add_argument('--preset',default='afternoon',choices=['afternoon','blue-hour'])
    parser.add_argument('--disable-occlusion',action='store_true')
    parser.add_argument('--frames',type=int,default=135)
    parser.add_argument('--resolution',default='1920x1080')
    args=parser.parse_args()
    report=capture(args.stage.resolve(),args.work.resolve(),args.views,args.preset,
        not args.disable_occlusion,args.frames,args.resolution)
    write_json(args.work/'tile.json',check_tiles(args.stage))

