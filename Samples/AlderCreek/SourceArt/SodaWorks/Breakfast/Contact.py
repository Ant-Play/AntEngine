"""Static visibility on worktops. Measure the unoccluded hemisphere in the final prop layout."""
from math import pi, sin, cos, sqrt
import json
import numpy as np
import bpy
from mathutils.bvhtree import BVHTree
from Surface import box_filter, packed, norm, image_pixels
from TownMaterials import png, tile_noise

# s increases along the counter (+Y), t toward the dining room (-X).
TOP = (3.99,1.16,1.117,5.92,1.54)
BACK = (5.19,1.10,1.000,6.40,.82)


def visibility(objects, area, width, height, count=32):
    x1,y0,z,length,depth=area
    # Only surfaces above this deck, independent of lights and time of day.
    points,faces=[],[]
    for obj in objects:
        mesh=obj.data
        assert obj.matrix_world.is_identity, obj.name
        coords=np.empty(len(mesh.vertices)*3,np.float32)
        mesh.vertices.foreach_get('co',coords)
        coords=coords.reshape(-1,3)
        tri=np.empty(len(mesh.loop_triangles)*3,np.int32)
        mesh.loop_triangles.foreach_get('vertices',tri)
        tri=tri.reshape(-1,3)
        v=coords[tri]
        lo,hi=v.min(axis=1),v.max(axis=1)
        keep=(hi[:,2]>z+.00048)&(lo[:,2]<z+.32)&(hi[:,0]>x1-depth-.17)&(lo[:,0]<x1+.17)
        keep&=(hi[:,1]>y0-.13)&(lo[:,1]<y0+length+.13)
        # Ignore triangles crossing the work surface from below, including the rounded nosing.
        keep&=lo[:,2] > z-.007
        used,ind=np.unique(tri[keep].ravel(),return_inverse=True)
        faces.extend((ind.reshape(-1,3)+len(points)).tolist())
        points.extend(coords[used].tolist())
    if not faces:
        raise ValueError('Missing occluders')
    tree=BVHTree.FromPolygons(points,faces,all_triangles=True)
    cast=tree.ray_cast
    # Equal-area strata on a disk give cosine-weighted hemisphere directions.
    directions=[]
    for i in range(count):
        rho=sqrt((i+.5)/count)
        a=i*2.3999632297
        directions.append((rho*cos(a),rho*sin(a),sqrt(1-rho*rho)))
    visibility=np.ones((height,width),np.float32)
    print('Tracing',len(faces),'triangles',width*height*count,'rays',flush=True)
    for j,row in enumerate(visibility):
        x=x1-depth*(j+.5)/height
        for i in range(width):
            hit=0.
            pos=(x,y0+length*(i+.5)/width,z+.00032)
            for d in directions:
                t=cast(pos,d,.295)[3]
                if t is not None:
                    hit+=(1-t/.295)**2
            row[i]=max(.115,1.-hit/count)
    return .72*visibility+.28*box_filter(visibility,1)


def resample(a,w,h):
    # Upsample at texel centres. Clamp outside the active footprint.
    def axis(data,n):
        t=np.clip((np.arange(n,dtype='f')+.5)*len(data)/n-.5,0,len(data)-1)
        i=t.astype('i')
        f=(t-i).astype('f')[:,None]
        return data[i]*(1-f)+data[np.minimum(i+1,len(data)-1)]*f
    return axis(axis(a,h).T,w).T.copy()


def paint_uv(obj, mat, area, source=None):
    x1,y0,z,length,depth=area
    mesh=obj.data
    src=mesh.materials.find((source or mat).name)
    slot=mesh.materials.find(mat.name)
    if slot<0:
        slot=len(mesh.materials)
        mesh.materials.append(mat)
    uv=mesh.uv_layers.active.data
    changed=0
    for face in mesh.polygons:
        if face.material_index!=src:
            continue
        if source and (face.normal.z<.98 or abs(face.center.z-z)>.001):
            continue
        face.material_index=slot
        for n in face.loop_indices:
            x,y,h=mesh.vertices[mesh.loops[n].vertex_index].co
            # Continue the stone grain around the rolled front lip with a return.
            u=(y-y0)/length
            v=(x1-x)/depth
            if h<z-.001:
                v+=(1 if v>.5 else -1)*(z-h)/depth
            uv[n].uv=(u,v)
        changed+=1
    if not changed:
        raise ValueError('No surface for '+mat.name)
    mesh.update()


def normals(height):
    dx,dy=(np.roll(height,1,axis=i)-np.roll(height,-1,axis=i) for i in (1,0))
    xyz=np.dstack((dx,dy,np.ones_like(dx)))
    return .5+.5*xyz/np.linalg.norm(xyz,axis=2,keepdims=True)


def tabletop(f,ao):
    # A single warm-grey veined slab. Retain mineral detail from the reference
    # stone, sampled within individual tiles to avoid grout joints across its edge.
    width,height=4096,1024
    x1,y0,_,length,depth=TOP
    x=x1-(np.arange(height,dtype='f')[:,None]+.5)*depth/height
    y=y0+(np.arange(width,dtype='f')[None,:]+.5)*length/width
    files=f.paths('countertop')
    ref=f.sources['marble_01']['files']['Diffuse']
    source=image_pixels(f.maps.raw/ref['file'])
    rng=np.random.default_rng(2741)
    def field(u,v):
        return resample(rng.normal(size=(v,u)).astype('f'),width,height)
    cloud=field(27,9)
    fine=field(480,115)
    pigment=rng.standard_normal((height,width),dtype='f')
    warp=field(19,5)*.45+.135*field(61,17)+.032*field(214,53)
    grain_x=(.131+.051*np.sin(4.2*y-2.14*x+.34*cloud))
    grain_y=(.127+.045*np.sin(2.22*y+6.8*x+.055*warp))
    grain=source[(grain_y*len(source)).astype(int),(grain_x*len(source)).astype(int),1]
    grain-=grain.mean()
    u=3.17*y+5.6*x+warp+.67*np.sin(y*3.84)
    vein=np.exp(-np.square(np.sin(u)*24.))*(.51+.22*cloud)
    vein+=.32*np.exp(-np.square(np.sin(u*2.9+warp)*37.))
    base=.72+grain*.61-.071*vein+.017*cloud+.018*fine+.019*pigment
    base+=.035*np.sin(1.56*x+4*y+warp)
    # Fine, broken coffee residue around previously occupied settings, not a repeating decal.
    stain=np.zeros_like(base)
    for a,b,r in [(2.884,4.143,.044),(2.966,5.913,.036),(3.418,5.541,.049),
                  (2.803,2.482,.031),(2.936,3.893,.039),(3.111,4.27,.042)]:
        q=np.hypot(x-a,y-b)
        angle=np.arctan2(y-b,x-a)
        stain+=np.exp(-((q-r+.0008*fine)/.0021)**2)*np.clip(.54+.47*np.cos(angle*2.43)+.32*pigment,0,1)
        for j in range(7):
            dx,dy=rng.uniform(-.07,.07,2)
            v=np.hypot(x-a-dx,y-b-dy)
            stain+=np.clip(1.-(v/rng.uniform(.001,.0034))**2,0,1)
    stain=np.clip(stain,0,1)
    color=base[...,None]*np.array([1.02,1,.966],np.float32)
    color-=stain[...,None]*np.array([.084,.139,.177],np.float32)
    # The high-traffic leading edge is burnished. Cleaning swirls are in roughness.
    rub=np.exp(-((x-2.596)/.123)**2)
    wipes=np.sin(241*np.hypot(x-2.36,y-4.31)+.51*fine+.54*cloud)*.023
    rough=.358-.114*rub+.038*cloud+.026*field(54,46)+.031*pigment+.128*stain+wipes
    bump=.014*pigment+.006*fine+.033*stain-.009*vein
    occ=resample(ao,width,height)
    packed_surface=np.dstack((occ,np.clip(rough,.154,.595),np.zeros_like(base)))
    for path,data in zip(files,(color,normals(bump),packed_surface)):
        png(path,packed(data))
    return files


def deck(f,ao):
    w,h=2048,256
    rng=np.random.default_rng(7189)
    files=f.paths('passthrough')
    rough=rng.normal(size=(h,w)).astype('f')
    draw=resample(rng.normal(size=(211,15)).astype('f'),w,h)
    aging=resample(rng.normal(size=(21,97)).astype('f'),w,h)
    col=(.74+.02*rough+.025*aging)[:,:,None]*np.array([1.,.973,.943],np.float32)
    orm=np.dstack((resample(ao,w,h),.38+.039*draw+.056*aging+.027*rough,np.full_like(draw,.902)))
    for path,d in zip(files,(col,normals(.038*draw+.017*rough),orm)):
        png(path,packed(d))
    return files


def decks(work,objects, f, path):
    # Load just the meshes from the finished service group in memory. Do not
    # link them into the Redbird export or count them twice in the packaged scene.
    # Hold the imported hierarchy only while tracing. An unlinked collection can
    # otherwise keep a second copy of each packed appliance texture in this file.
    def ids():
        return {block for name in ('collections','objects','meshes','materials','images','node_groups')
                for block in getattr(bpy.data,name)}
    existing=ids()
    with bpy.data.libraries.load(str(path),link=False) as (available,selected):
        selected.collections=['Export']
    transient=ids()-existing
    occluders=[o for o in selected.collections[0].all_objects if o.type=='MESH']
    occluders+=[objects[k] for k in ['redbird.counter','redbird.bar']]
    report={}
    for name,area,size,recipe in [('front',TOP,(1152,300),tabletop),('back',BACK,(1024,128),deck)]:
        ao=visibility(occluders,area,*size)
        report[name]=dict(width=size[0],height=size[1],raysPerPoint=32,lowest=float(ao.min()),
                          percentBelow90=float(100*np.mean(ao<.9)),average=float(ao.mean()))
        if not np.isfinite(ao).all() or ao.min()>.65 or not .5<ao.mean()<1:
            raise ValueError(report[name])
        maps=recipe(f,ao)
        if name=='front':
            mat=bpy.data.materials['Soda Honed vein cut']
            f.maps.apply(mat,None,files=maps,vt=True)
            paint_uv(objects['redbird.counter'],mat,area)
        else:
            mat=f.textured('Counter service stainless',maps,vt=True)
            paint_uv(objects['redbird.bar'],mat,area,bpy.data.materials['Soda Scotch finish'])
    bpy.data.batch_remove(ids=tuple(transient))
    (work/'contact.json').write_text(json.dumps(report,indent=2))
    print(report,flush=True)
