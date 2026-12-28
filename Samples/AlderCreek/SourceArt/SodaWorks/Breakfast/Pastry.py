"""The display cake, beverage textures and plated edges."""
import bpy
import numpy as np
from pathlib import Path
import json
from math import sin,cos
from Surface import packed
from Contact import normals
from TownMaterials import png,tile_noise
from Stock import Stock
from Panels import Panel
from CoachSurface import arc
from Buildings import extend,prune


def clear_pie(o):
    target=o['redbird.counter']
    removed_lead=[]
    def remove(m,a,b):
        # Legacy brand letters were separate shells, 8 mm above the worktop
        # even where nobody got a printed mat.
        # Preserve the cable gland at each end. Remove only the original polygonal lead.
        if m=='Soda Vulcanised isolation pad' and a.x>3.24 and 5.4<a.y and b.y<5.63 and b.x-a.x>.35:
            removed_lead.append((a,b))
            return True
        if m=='Cherry piping' and a.z>1.123 and b.z<1.127:
            return True
        return (2.85<a.x and b.x<3.355 and 3.318<a.y and b.y<3.799 and a.z>1.112
           and m in ('Baked pastry','Brushed aluminum','Cherry pie filling','Demerara sugar',
                     'Honey egg wash','Morello skin'))
    count=prune(target,remove)
    if count<5000:
        raise ValueError('No former pie to replace')
    if len(removed_lead)!=1:
        raise ValueError('Expected exactly one power cord')
    print('Removed former pie and logo vertices',count,flush=True)


def plate_croissant(table,plate):
    # Align the pastry to the actual serving plate. Preserve the scan's split normals.
    # Measure clearance against the uppermost plate at the five millimetre rim as
    # well as on the flatter centre. All coordinates are in the shared room frame.
    from mathutils.bvhtree import BVHTree
    mesh=table.data
    slot=mesh.materials.find('Study croissant 0')
    indices={i for poly in mesh.polygons if poly.material_index==slot for i in poly.vertices}
    if not indices:
        raise ValueError('Missing pastry')
    verts=[mesh.vertices[i]for i in indices]
    centre=[(min(v.co[j] for v in verts)+max(v.co[j] for v in verts))/2 for j in (0,1)]
    for v in verts:
        v.co.x+=3.036-centre[0]
        v.co.y+=5.03-centre[1]
    bvh=BVHTree.FromObject(plate,bpy.context.evaluated_depsgraph_get())
    clear=[]
    for v in verts:
        x,y,z=v.co
        hit=bvh.ray_cast((x,y,1.214),(0,0,-1),.1)[0]
        if hit is None:
            raise ValueError('Pastry extends outside the saucer')
        clear.append(z-hit.z)
    dz=-min(clear)
    for v in verts:
        v.co.z+=dz
    mesh.update()
    return dict(pastryVertices=len(verts),position=[3.036,5.03],deltaZ=dz,
                minClearance=min(clear)+dz,underPlate=sum(t+dz<-.0001 for t in clear))


def cake(o,f):
    table=o['silver.counter.cake']
    seating=plate_croissant(table,o['silver.counter.place'])
    print('Plate contact',seating,flush=True)
    (f.work/'pastry.json').write_text(json.dumps(seating,indent=2))
    source=json.loads(Path(__file__).with_name('Sources.json').read_bytes())['assets']
    stock=Stock(f.palette,f.maps,source)
    stock.place('cakes','carrot_cake',(3.134,3.555,1.131),.266,-.685)
    tmp=stock.flush(table.users_collection[0],'cakes','House carrot cake')
    tmp.data.uv_layers.active.name=table.data.uv_layers.active.name
    bpy.ops.object.select_all(action='DESELECT')
    tmp.select_set(True)
    table.select_set(True)
    bpy.context.view_layer.objects.active=table
    bpy.ops.object.join()
    p=Panel('Carrot cake salver','cake.dish',.43)
    p.turned((3.134,3.555,1.117),[(.102,0),(.107,.002),(.108,.006),(.115,.009),
             (.146,.011),(.162,.016),(.168,.02),(.167,.023),(.164,.025),
             (.158,.024),(.147,.019),(.138,.015),(.128,.014)],f.porcelain,72)
    for r,z in ((.163,1.1417),(.16,1.1414)):
        p.sweep([(3.134+r*cos(t),3.555+r*sin(t),z) for t in arc(72)],.00073,f.wine,6)
    extend(o['silver.counter.place'],p)


def sweet(f):
    n=512
    a=np.arange(n,dtype='f')/n
    u,v=np.meshgrid(a,a)
    rng=np.random.default_rng(94)
    roll=lambda k:tile_noise(n,k,k,rng)
    noise=rng.standard_normal((n,n),dtype='f')
    jam=roll(41)
    berry=roll(117)
    milk=roll(13)
    speck=np.clip((berry+.31*jam+.19*noise-1.04)*4.,0,1)
    value=.973+.038*jam+.083*milk+.023*noise
    color=value[...,None]*np.array([.901,.632,.524],np.float32)
    color-=np.array([.23,.389,.312],np.float32)*speck[...,None]
    paths=f.paths('strawberry')
    orm=np.dstack((1-.144*speck,.492+.074*jam,np.zeros_like(u)))
    for path,data in zip(paths,(color,normals(.044*berry-.041*speck),orm)):
        png(path,packed(data))
    malt=f.textured('Strawberry crush',paths)
    paths=f.paths('cream')
    color=np.array([.949,.882,.768],np.float32)*(.974+.019*jam+.025*noise-.058*speck)[...,None]
    orm=np.dstack((1-.094*speck,.568+.063*jam,np.zeros_like(u)))
    for path,data in zip(paths,(color,normals(.056*noise+.026*berry-.05*speck),orm)):
        png(path,packed(data))
    cream=f.textured('Cream and vanilla',paths)
    # The helical band is printed into one continuous sheet around the tube.
    red=(u+v*11)%1<.386
    fibers=(1-.029*noise+.012*milk)[...,None]
    color=np.where(red[...,None],np.array([.608,.124,.109],np.float32),
                   np.array([.966,.914,.842],np.float32))*fibers
    paths=f.paths('paper-straw')
    for path,data in zip(paths,(color,normals(.017*noise),orm)):
        png(path,packed(data))
    straw=f.textured('Barber stripe',paths)
    return malt,cream,straw
