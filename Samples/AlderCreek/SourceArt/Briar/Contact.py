"""Sample local contact against the authored mesh, then pack the result for glTF."""
from math import pi,sqrt,sin,cos
from mathutils import Vector
from mathutils.bvhtree import BVHTree
import bpy,numpy as np
from Surface import image_pixels,packed
from TownMaterials import png
from PrepareArt import write_json

def hemi(count):
    # Cosine-weighted directions. A per-vertex phase keeps adjacent samples
    # from resolving the same cut through a sharp edge.
    for k in range(count):
        t=(k+.5)/count
        angle=2.399963229728653*k
        yield cos(angle)*sqrt(t),sin(angle)*sqrt(t),sqrt(1-t)

def projection(f):
    # A short world-space horizon avoids transferring distant hair shadows to
    # a moving face. Use only actual supported hair cores, never opaque proxies
    # for the masked wisp cards or the eyelash fringes.
    verts=[];faces=[]
    for ob in f.export.all_objects:
        if ob.type!='MESH':continue
        tag=ob['antId'].split('.')[-1]
        if tag not in ('skin','eyeballs','hollywood-waves'):continue
        start=len(verts)
        verts.extend(v.co.copy()for v in ob.data.vertices)
        for poly in ob.data.polygons:
            if tag=='hollywood-waves'and poly.material_index>=3:continue
            if poly.center.z<1.417:continue
            faces.append(tuple(start+v for v in poly.vertices))
    spatial=BVHTree.FromPolygons(verts,faces)
    directions=list(hemi(63))
    mesh=f.skin.data
    # Vertex-sampled visibility. The back side of the neck shares no frontal
    # landmark chart, so omit it from this projection.
    result=np.ones(len(mesh.vertices),dtype='f')
    sampled=0
    for v in mesh.vertices:
        p=v.co
        if p.z<1.439 or p.z>1.659 or abs(p.x)>.078 or p.y>-.058:continue
        n=v.normal.normalized()
        if n.y>.12:continue
        u=n.orthogonal().normalized()
        b=n.cross(u)
        angle=2.1741*v.index
        a=u*cos(angle)+b*sin(angle);b=n.cross(a)
        occlusion=0.
        origin=p+n*.000148
        for x,y,z in directions:
            dist=spatial.ray_cast(origin,x*a+y*b+z*n,.041)[3]
            if dist is not None:
                t=max(0.,min(1.,(dist-.001)/.04))
                occlusion+=1-t*t*(3-2*t)
        result[v.index]=1.-.816*occlusion/len(directions)
        sampled+=1
    if sampled<2000:raise ValueError('No facial coverage')
    # Rasterize the closest layer in the same chart used by the skin albedo.
    size=512
    vis=np.ones((size,size),dtype='f')
    offset=np.full_like(vis,.1)
    points=np.array([v.co[:] for v in mesh.vertices],dtype='f')
    uv=np.asarray([v.uv[:] for v in mesh.uv_layers.active.data])*size-.5
    for tri in mesh.loop_triangles:
        if tri.material_index!=1:continue
        ids=list(tri.vertices)
        layer=points[ids,1]
        if layer.min()>-.055:continue
        p,q,r=uv[list(tri.loops)]
        s=q-p;t=r-p
        det=s[0]*t[1]-s[1]*t[0]
        if abs(det)<.00001:continue
        x,y=np.maximum(0,np.ceil(np.minimum(p,np.minimum(q,r)))).astype(int)
        x1,y1=np.minimum(size,np.floor(np.maximum(p,np.maximum(q,r)))+1).astype(int)
        if x1<=x or y1<=y:continue
        dx=np.arange(x,x1)-p[0]
        dy=np.arange(y,y1)[:,None]-p[1]
        v=(dx*t[1]-dy*t[0])/det;w=(dy*s[0]-dx*s[1])/det;u=1.-v-w
        z=layer[0]*u+layer[1]*v+layer[2]*w
        patch=offset[y:y1,x:x1]
        inside=(v>=0)&(u>=0)&(w>=0)&(patch>z)
        patch[inside]=z[inside]
        values=result[ids]
        vis[y:y1,x:x1][inside]=(u*values[0]+v*values[1]+w*values[2])[inside]
    for _ in range(2):
        for axis in (0,1):vis=.25*np.roll(vis,1,axis)+.5*vis+.25*np.roll(vis,-1,axis)
    existing=f.work/'porcelain-orm.png'
    pixels=image_pixels(existing)
    idx=np.arange(len(pixels))*size/len(pixels)
    i=idx.astype('i')
    j=np.minimum(i+1,size-1)
    x=idx-i
    horiz=vis[:,i]*(1-x)+vis[:,j]*x
    ao=horiz[i,:]*(1-x[:,None])+horiz[j,:]*x[:,None]
    pixels[:,:,0]=np.minimum(ao,pixels[:,:,0])
    new=f.work/'porcelain-ambient.png'
    png(new,packed(pixels))
    channel=f.skin.data.materials[1].node_tree
    split=next(n for n in channel.nodes if n.type=='SEPARATE_COLOR')
    node=split.inputs[0].links[0].from_node
    refreshed=f.maps.texture(channel,new,2)
    channel.links.new(refreshed.outputs[0],split.inputs[0])
    channel.nodes.remove(node)
    return dict(sampledVertices=sampled,hemisphereRays=sampled*len(directions),radiusMetres=.041,
                minimum=float(np.min(pixels[:,:,0])),mean=float(pixels[:,:,0].mean()))

def fit(f):
    trace=projection(f)
    output=bpy.data.node_groups.get('glTF Material Output')
    if output is None:
        output=bpy.data.node_groups.new('glTF Material Output','ShaderNodeTree')
        output.interface.new_socket(name='Occlusion',in_out='INPUT',socket_type='NodeSocketFloat')
        output.nodes.new('NodeGroupInput')
        output.nodes.new('NodeGroupOutput')
    linked=set()
    for obj in f.export.all_objects:
        if obj.type!='MESH':continue
        for mat in obj.data.materials:
            if not mat or mat.name in linked or not mat.node_tree:continue
            graph=mat.node_tree
            pr=graph.nodes.get('Principled BSDF')
            if not pr:continue
            g,b=[pr.inputs[prop].links for prop in ('Roughness','Metallic')]
            if not g or not b:continue
            split=g[0].from_node
            if (split.type!='SEPARATE_COLOR' or b[0].from_node!=split or
                g[0].from_socket!=split.outputs[1]or b[0].from_socket!=split.outputs[2]):continue
            # Only pack authored ORM images. Uniform grey roughness is not AO.
            texture=split.inputs[0].links[0].from_node
            if texture.type!='TEX_IMAGE' or not texture.image:continue
            name=texture.image.name.lower()
            if not ('-orm' in name or '-ambient' in name or 'briar-' in name):continue
            target=next((node for node in graph.nodes if node.type=='GROUP'and node.node_tree==output),None)
            if not target:
                target=graph.nodes.new('ShaderNodeGroup')
                target.node_tree=output
                target.location=(-49,-717)
            graph.links.new(split.outputs[0],target.inputs['Occlusion'])
            linked.add(mat.name)
    assert 'Nora porcelain' in linked and 'Nora lake' in linked
    trace['materials']=sorted(linked)
    print('Baked visibility',trace,flush=True)
    write_json(f.root/'layers/ambient.json',trace)
