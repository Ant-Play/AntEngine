"""Split large mixed plant meshes on connected islands for visibility and lamp culling."""
import bpy
import numpy as np
from mathutils import Vector
from TownLayout import CEDAR_ROWS
from PrepareArt import write_json


def split(obj,sites):
    # First label every connected component. A wind-bent spray, leaf or limb
    # must never be cut at a grid plane. No new edge vertices are generated.
    src=obj.data
    assert len(src.uv_layers)==1 and not obj.modifiers
    xyz=np.zeros((len(src.vertices),3),dtype='f')
    src.vertices.foreach_get('co',xyz.ravel())
    uv=np.zeros((len(src.loops),2),dtype='f')
    src.uv_layers.active.data.foreach_get('uv',uv.ravel())
    faces=np.zeros((len(src.polygons),2),dtype='i')
    starts=np.zeros(len(faces),dtype='i')
    src.polygons.foreach_get('loop_start',starts)
    ids=np.zeros(len(src.loops),dtype='i')
    src.loops.foreach_get('vertex_index',ids)
    mat=np.zeros(len(faces),dtype='i')
    src.polygons.foreach_get('material_index',mat)
    smooth=np.zeros(len(faces),dtype=bool)
    src.polygons.foreach_get('use_smooth',smooth)
    edges=np.zeros((len(src.edges),2),dtype='i')
    src.edges.foreach_get('vertices',edges.ravel())
    parents=list(range(len(xyz)))
    def root(i):
        while parents[i]!=i:
            parents[i]=parents[parents[i]]
            i=parents[i]
        return i
    for a,b in edges.tolist():
        i,j=root(a),root(b)
        if i!=j:parents[max(i,j)]=min(i,j)
    component=np.array([root(i) for i in range(len(xyz))])
    lens=np.diff(np.append(starts,len(ids)))
    groups=np.asarray([((xyz[:,0]-x)**2+(xyz[:,1]-y)**2)for x,y,*_ in sites]).argmin(axis=0)
    groups=groups[component]
    fv=groups[ids[starts]]
    assert np.all(groups[ids]==np.repeat(fv,lens))
    source=obj['antId']
    total=0
    report=dict(source=source,extent=np.ptp(xyz,axis=0).tolist(),triangles=int(np.sum(lens-2)),cells=[])
    for index in sorted(set(fv.tolist())):
        cell=fv==index
        loops=np.repeat(cell,lens)
        corners=ids[loops]
        used,indices=np.unique(corners,return_inverse=True)
        points=xyz[used]
        offsets=np.cumsum(lens[cell])
        # Preserve original n-gons, smoothing, texture corners and material names.
        topology=np.split(indices,offsets[:-1])
        mesh=bpy.data.meshes.new(source+f' part {index}')
        mesh.from_pydata(points.tolist(),[],[poly.tolist()for poly in topology])
        material_ids,local=np.unique(mat[cell],return_inverse=True)
        for slot in material_ids:mesh.materials.append(src.materials[int(slot)])
        mesh.polygons.foreach_set('material_index',local.astype('i'))
        mesh.polygons.foreach_set('use_smooth',smooth[cell])
        mesh.uv_layers.new(name=src.uv_layers.active.name)
        mesh.uv_layers.active.data.foreach_set('uv',uv[loops].ravel())
        mesh.update()
        check=np.empty((len(mesh.loops),2),dtype='f')
        mesh.uv_layers.active.data.foreach_get('uv',check.ravel())
        assert np.array_equal(uv[loops],check)
        keys=np.empty(len(mesh.polygons),dtype='i')
        mesh.polygons.foreach_get('material_index',keys)
        assert np.array_equal(material_ids[keys],mat[cell])
        if not report['cells']:
            piece=obj
        else:
            piece=obj.copy()
            obj.users_collection[0].objects.link(piece)
            piece.name=obj.name+' zone '+str(index)
            piece['antId']=source+'.zone.'+str(index)
        piece.data=mesh
        triangles=int((lens[cell]-2).sum())
        total+=triangles
        report['cells'].append(dict(id=piece['antId'],size=np.ptp(points,axis=0).tolist(),triangles=triangles))
    if report['triangles']!=total:raise ValueError('Partition coverage')
    print('GROVE',source,len(report['cells']),report['triangles'],flush=True)
    return report


def partition(objects,work):
    # The two high planters stay with the shop. They previously overlapped
    # the new pastry rack and breadboard. Set them on the clear counter ends.
    pots=objects['silver.shop.plants'].data
    for v in pots.vertices:
        if v.co.x<-.9:
            v.co.x+=1.051
            v.co.y+=.151
        elif v.co.x<2.6:
            v.co.x-=1.935
            v.co.y+=.064
    pots.update()
    layout={
        'silver.trees.seeds':[(-13.8,-3.11),(-8.93,-3.11),(10.78,-3.11),(20.45,-9.8),(-11.46,-9.8)],
        'silver.trees.grates':[(-13.8,-1.62),(-8.93,-2.28),(10.78,-2.03),(20.45,-11.18),(-11.46,-11.08)],
        'silver.trees.lane':[(-4.81,14.31),(10.31,14.36),(-12.51,13.84),(-3.54,7.94),(12.66,8.87),(21.90,9.1)],
        'silver.garden.shrubs':[(-5.49,11.332),(-11.407,9.27),(3.284,18.208),(-1.732,26.83),(4.318,24.746),
            (-10.133,15.875),(13.449,21.423),(13.21,12.7),(4.7,6.59),(-3.97,7.81),(-3.012,3.86),(5.818,21.809),(-2.17,15.28)]}
    layout.update({'silver.trees.pine.'+str(i):v for i,v in enumerate(CEDAR_ROWS)})
    result=[split(objects[key],anchors)for key,anchors in layout.items()]
    write_json(work/'block/cells.json',result)

