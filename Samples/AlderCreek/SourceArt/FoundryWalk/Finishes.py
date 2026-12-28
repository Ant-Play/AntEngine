"""Measured scan detail for secondary metals and painted joinery, and rolled sheet glass."""
from math import tau
import bpy
import numpy as np
from Surface import packed,norm,box_filter
from TownMaterials import png,tile_noise


def bake(maps,kind):
    files=tuple(maps.root/('walk-'+kind+'-'+s+'.png') for s in ('color','normal','response'))
    if all(f.is_file() for f in files):return files
    glass=kind=='window'
    size=1024 if glass or kind=='iron' else 512
    rng=np.random.default_rng(32560)
    a,n,arm=maps.source('concrete_floor_worn_001' if kind!='wood' else 'oak_wood_planks',size)
    lum=a.mean(axis=2)
    pores=np.clip((lum.mean()-lum)/max(lum.std(),.001),-2,3)
    slow=tile_noise(size,7,12,rng)
    streak=tile_noise(size,69,4,rng)
    grain=tile_noise(size,size//2,size//2,rng)
    clouds=tile_noise(size,19,22,rng)
    u,v=np.meshgrid(np.arange(size,dtype=np.float32)/size,np.arange(size,dtype=np.float32)/size)
    # Most of the scanner's large-scale shading is removed before tinting.
    # Weathering changes the lobe and normal as well as the pigment.
    if glass:
        roll=tile_noise(size,6,3,rng)*.007+tile_noise(size,21,8,rng)*.0017
        runs=tile_noise(size,173,5,rng)*.23+streak*.64
        lower=np.exp(-v*21)+np.exp(-(1-v)*40)
        haze=np.clip(.039+lower*.22+slow*.054+runs*.061+pores*.019+grain*.032,0,.32)
        c=np.stack([1-.39*haze,1-.32*haze,1-.285*haze],axis=2)
        rough=.126+haze*.59+grain*.019
        metal=0.
        n=norm(n,.006)
        n[:,:,0]+=roll+streak*.0018
        n[:,:,1]+=.0043*clouds+.0017*np.sin(tau*14*v)
        ao=np.ones_like(lum)
    elif kind=='wood':
        c=np.repeat(np.clip(.897+(lum-lum.mean())*.72,.36,1)[...,None],3,axis=2)
        n=norm(n,.45)
        rough=.54+.13*pores+.06*slow
        metal=0.
        ao=np.clip(arm[:,:,0],.51,1)
    else:
        width,metal,depth={'iron':(.417,.72,.14),'brass':(.323,.868,.064),
                           'paint':(.367,.119,.083),'nickel':(.238,.921,.033)}[kind]
        tarnish=np.clip(.31*pores+.19*slow+.108*clouds+.16*streak-.312,0,1)
        if kind=='nickel':tarnish*=.38
        pits=np.clip((pores+grain*.777-1.71)*1.25,0,1)
        # Fine polishing lines have a different scale from streaks on painted panels.
        grainline=tile_noise(size,8,size,rng)
        rough=width+.052*slow+.047*streak+.019*grain+.033*grainline+.18*tarnish+.079*pits
        metal=metal*(1-.41*tarnish)
        n=norm(n,depth)
        n[:,:,1]+=(grainline-np.roll(grainline,1,axis=0))*.012
        c=np.repeat((.947-.027*pores-.091*tarnish-.017*grain)[...,None],3,axis=2)
        if kind=='brass':
            c[:,:,0]-=.136*tarnish
            c[:,:,1]+=.061*tarnish
        elif kind=='iron':
            c[:,:,0]+=.041*streak
            c[:,:,2]-=.123*tarnish
        ao=np.clip(.86+.14*arm[:,:,0]-.14*pits,0,1)
    response=np.stack([ao,np.clip(rough,.085,.94),np.ones_like(rough)*metal],axis=2)
    for path,data in zip(files,(c,n,response)):png(path,packed(data))
    return files


def glass_uv(k,m):
    # The imported plate glass may be curved, and the old ribbons have null UVs.
    # Project onto the dominant facade plane, with metre-scale waviness.
    for obj in k.objects.values():
        if obj.type!='MESH' or obj.data.materials.find(m.name)<0:continue
        mesh=obj.data
        uv=mesh.uv_layers.active or mesh.uv_layers.new()
        for face in mesh.polygons:
            if mesh.materials[face.material_index]!=m:continue
            normal=obj.matrix_world.to_3x3()@face.normal
            axis=0 if abs(normal.y)>=abs(normal.x) else 1
            coords=[obj.matrix_world@mesh.vertices[i].co for i in face.vertices]
            bottom=min(pt.z for pt in coords)
            for loop,pt in zip(face.loop_indices,coords):
                uv.data[loop].uv=(pt[axis]*.5263+.312,(pt.z-bottom)*.487+.023)
        mesh.update()


def finish_materials(k):
    edited={}
    for m in list(bpy.data.materials):
        if not m.users or not m.node_tree or 'Principled BSDF' not in m.node_tree.nodes:continue
        if any(n.type=='TEX_IMAGE' and n.image for n in m.node_tree.nodes):continue
        name=m.name
        key=None
        if name in ('Pale green plate glass','Upstairs rolled glass','Market display glazing'):
            if not m.get('antThinGlass'):raise ValueError(name)
            key='window'
            glass_uv(k,m)
            m['antGlassThickness']=.0068
            m['antGlassIor']=1.517
        elif name.startswith(('Promenade ','Walk ')):
            tag=name.partition(' ')[-1]
            if tag in ('brushed nickel','aged brass','blackened metal','oak'):
                key={'brushed nickel':'nickel','aged brass':'brass','blackened metal':'iron','oak':'wood'}[tag]
            elif tag in ('oat enamel','cherry enamel','teal enamel','ink blue'):key='paint'
        elif name.endswith(('door and glazing metalwork','formed awning metal','ladder iron','ironwork','lamp castings','sage iron')):
            key='iron'
        elif name.endswith(('shadowed display lining','frame aged enamel')):key='paint'
        elif name in ('Honey brass','Hand-painted gilt','Carriage bolts'):key='brass'
        if not key:continue
        shader=m.node_tree.nodes['Principled BSDF']
        tint=tuple(shader.inputs['Base Color'].default_value[:3])
        k.maps.apply(m,key,tint,files=bake(k.maps,key))
        edited[name]=key
    return edited
