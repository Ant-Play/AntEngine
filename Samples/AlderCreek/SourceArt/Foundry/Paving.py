"""Generate metric relief from the same captured stone as the three virtual maps.
The outer support ring always meets neighbouring tiles at the analytic road crown.
"""
from pathlib import Path
import sys

import bpy
import numpy as np

here = Path(__file__).resolve().parent
sys.path[:0] = list(map(str, (here, here.parent, here.parents[1], here.parent/'StreetStudy',
                             here.parent/'Districts')))
from BuildPavement import relief, SEEDS
from Surface import image_pixels, packed, box_filter, SOURCES
from TownMaterials import png, tile_noise
from PrepareArt import ASSETS, digest, write_json


def normalize(n):
    return n / np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1.e-5)


def build(work,name):
    size=2048
    original=work/'base/SourceArt'/ASSETS[name]/(name+'.blend')
    bpy.ops.wm.open_mainfile(filepath=str(original),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    mesh, = (o.data for o in bpy.data.collections['Export'].all_objects if o.type=='MESH')
    inputs={}
    def load(path, item):
        f=path/item['file']
        inputs[f.name]=digest(f)
        if inputs[f.name]!=item['sha256']:raise ValueError(f)
        a=image_pixels(f)
        if a.shape!=(size,size,3):raise ValueError((f,a.shape))
        return a
    road=name in ('ChipSeal','Macadam','RoadMend')
    unit=np.arange(size,dtype=np.float32)/size
    u,v=unit[None,:],unit[:,None]
    edge=np.clip(np.minimum(np.minimum(u,1-u),np.minimum(v,1-v))*30.,0.,1.)
    edge=edge**2*(3.-2.*edge)
    rng=np.random.default_rng(SEEDS[name]+280)
    rind=tile_noise(size,5,4,rng)
    noise=tile_noise(size,71,62,rng)
    width=2.5 if road else 1.15
    legacy,(paint,n0,q0)=relief(name,not road,size)
    if road:
        import json
        record=json.loads((here/'PavingSources.json').read_bytes())['sets']
        variant='road_damaged_clean' if name=='RoadMend' else 'asphalt_01'
        ix=record[variant]['files']
        def photo(role):
            t=load(work/'scans',ix[role])
            if name=='ChipSeal':
                # Rotate both the addressed texel and the tangent axes by 180 degrees.
                t=np.roll(t[::-1,::-1],(572,1019),axis=(0,1))
                if role=='nor_gl':t[...,:2]=1-t[...,:2]
            return t
        C,N,A=photo('diff'),photo('nor_gl')*2.-1.,photo('arm')
        dz=photo('disp')[:,:,0]
        # Macroscopic displacement remains in the mesh. Remove it from the
        # normal map so aggregate slopes are not added a second time.
        lo=box_filter(box_filter(dz,1),2)
        depth_mm=np.clip((lo-lo.mean())*7.35,-2.4,1.21)
        depth=(.001*depth_mm+.52*legacy)*edge
        depth=np.clip(depth,-.0028,.00125)
        Y=C.mean(axis=2)
        chroma=C-Y[...,None]
        base=Y/(.001+Y.mean())
        target=(.282 if name=='RoadMend' else .322)
        value=target*(base*.803+.197)+.253*(paint.mean(axis=2)-.298)+.016*rind
        rgb=value[...,None]*np.array([1.013,1.0,.981],np.float32)+chroma*.316
        occ=np.minimum(.49+.51*A[...,0],q0[...,0])
        rough=.72*A[...,1]+.28*q0[...,1]+.051*rind+.032*noise
        n=normalize(N)
        hp=n[:,:,:2]-box_filter(box_filter(n[:,:,:2],1),2)*.53
        # Support the local pits and repaired edges while filtering millimetre-scale sparkle.
        slopes=.72*hp+.265*(2*n0[:,:,:2]-1)
        slopes[...,0]*=.87
    else:
        cfg=SOURCES['concrete_floor_worn_001']['files']
        folder=work/'maps' if (work/'maps').is_dir() else work.parent/'silver/maps'
        C,N,A=[load(folder,cfg[key])for key in ('Diffuse','nor_gl','arm')]
        if name=='Terrazzo':
            C,N,A=[np.roll(t,(803,211),axis=(0,1)) for t in (C,N,A)]
        depth=legacy
        texture_var=(C-C.mean(axis=(0,1)))*.816
        rgb=(paint*.781+texture_var+(.056+.036*rind)[...,None])*np.array([1.013,1,.967],np.float32)
        occ=np.minimum(.23+.77*A[...,0],q0[...,0])
        rough=.33*A[...,1]+.67*q0[...,1]+.039*rind
        slopes=.58*(2.*N[:,:,:2]-1.)+.54*(2.*n0[:,:,:2]-1.)
    normals=normalize(np.dstack((slopes,np.ones_like(legacy))))*.5+.5
    orm=np.stack([occ,np.clip(rough,.37,.963),np.zeros_like(rough)],axis=2)
    positions=np.empty(len(mesh.vertices)*3,dtype=np.float32)
    mesh.vertices.foreach_get('co',positions)
    pts=positions.reshape(-1,3)
    px=np.rint(pts[:,0]*size/width).astype(int)%size
    py=np.rint(pts[:,1]*size/2).astype(int)%size
    if road:
        pts[:,2]=depth[py,px]
        boundary=(px==0)|(py==0)
        assert np.max(np.abs(pts[boundary,2]))<1.e-7
    mesh.vertices.foreach_set('co',positions)
    mesh.update()
    out=work/'built'
    destination=out/(name+'.blend')
    target=work/'cache/paving'
    target.mkdir(parents=True,exist_ok=True)
    nodes=[n for n in mesh.materials[0].node_tree.nodes if n.type=='TEX_IMAGE']
    assert len(nodes)==3
    replacements={}
    for node in nodes:
        old=node.image
        title=old['antId']
        if not old.get('antVirtualTexture'):raise ValueError(title)
        role=title.lower().split('-')[-1]
        t={'base':rgb,'normals':normals,'orm':orm}[role]
        path=target/(name+'-'+role+'.png')
        png(path,packed(t))
        im=bpy.data.images.load(str(path),check_existing=False)
        im.colorspace_settings.name=old.colorspace_settings.name
        for k,v in old.items():im[k]=v
        label=old.name
        old.name='original.'+label
        im.name=label
        im.pack()
        im.filepath_raw='//SurfaceMaps/'+path.name
        node.image=im
        replacements[title]=digest(path)
    assert len(replacements)==3
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(destination),compress=True)
    write_json(destination.with_suffix('.json'),dict(author=digest(original),source=digest(destination),
        maps=replacements,scans=inputs,triangles=len(mesh.polygons),rangeMm=[float(v)*1000 for v in [depth.min(),depth.max()]]))
    print(name, len(mesh.polygons), float(depth.min()),float(depth.max()),flush=True)


if __name__=='__main__':
    folder,*names=sys.argv[sys.argv.index('--')+1:]
    for name in names: build(Path(folder),name)

