"""Bake a uniformed cab attendant at the control lever, in railcar-local metres."""
from pathlib import Path
from math import pi
from mathutils import Matrix,Vector
import bpy, sys
from Fabrication import Draw
sys.path.insert(0,str(Path(__file__).resolve().parent.parent/'People'))
from PeoplePose import arm, reset_pose, aim


def build(col,f,work):
    scene=bpy.context.scene
    path=work/'built/Jean.blend'
    with bpy.data.libraries.load(str(path),link=False)as (data,loaded):
        loaded.collections=['Export']
    source=loaded.collections[0]
    scene.collection.children.link(source)
    rig=next(o for o in source.all_objects if o.type=='ARMATURE')
    rig.animation_data_clear()
    reset_pose(rig)
    bpy.context.view_layer.update()
    def position(x,y,z):
        return rig.matrix_world.inverted()@Vector((x,y,z))
    arm(rig,'l',position(.25,-.348,.921),(.0,-.82,-.387),.1,.56)
    arm(rig,'r',position(-.232,-.342,.866),(-.12,-.8,-.475),-.16,.46)
    bpy.context.view_layer.update()
    dg=bpy.context.evaluated_depsgraph_get()
    cloth=f.scanned("Inspector serge","fabric",(.027,.038,.064))
    cap=f.pigment("Service cap",(.021,.027,.031),.801)
    skin=f.pigment("Warm umber",(.318,.137,.086),.599)
    brow=f.pigment("Charcoal hair",(.029,.021,.014),.526)
    # Only exterior surfaces that can be seen through the windows. The active
    # uniform is coloured separately from Jean's and has no camera or strap.
    bake=Draw('Cab attendant and regulator','car.driver',.64)
    for o in source.all_objects:
        if o.type!='MESH':continue
        name=o['antId'].split('.')[-1]
        if name not in ('skin','cap','eyeballs','eyebrows','shaped-alpha-hair-cards','undercut',
                'cropped-olive-field-jacket','leather-footwear','tucked-crew-neck-camera-shirt',
                'fitted-slate-scouting-jeans','sweep'):continue
        ref=o.evaluated_get(dg)
        mesh=ref.to_mesh()
        m=cloth
        if name=='skin':m=skin
        if name in ('eyeballs','eyebrows','sweep','undercut','shaped-alpha-hair-cards'):m=brow
        if name in ('cap','leather-footwear'):m=cap
        if name=='tucked-crew-neck-camera-shirt':m=f.cream
        matrix=Matrix.Translation(Vector((-2.397,.0,.812)))@Matrix.Rotation(-pi*.5,4,'Z')@ref.matrix_world
        start=len(bake.vertices)
        bake.vertices.extend(tuple(matrix@v.co)for v in mesh.vertices)
        for poly in mesh.polygons:bake.face([start+n for n in poly.vertices],m,True)
        ref.to_mesh_clear()
    assert max(v[2]for v in bake.vertices)<2.585
    bake.finish_asset(col)
    scene.collection.children.unlink(source)

