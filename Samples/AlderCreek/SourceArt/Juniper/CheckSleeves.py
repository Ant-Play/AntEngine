"""Detect shirt triangles cut by the upper arm across bent-arm service poses."""
from pathlib import Path
import sys, bpy
from mathutils.bvhtree import BVHTree
import json
work=Path(sys.argv[sys.argv.index('--')+1])
source=Path(sys.argv[-1]) if len(sys.argv)-sys.argv.index('--')>2 else work/'finishedV2/Nora.blend'
bpy.ops.wm.open_mainfile(filepath=str(source),load_ui=False,use_scripts=False)
scene=bpy.context.scene
objects=bpy.data.collections['Export'].all_objects
rig=next(o for o in objects if o.type=='ARMATURE')
parts={o['antId'].split('.')[-1]:o for o in objects if o.type=='MESH'}
skin=parts['skin'];shirt=parts['fitted-coffeehouse-shirt']
arm=[]
for side,sign in (('l',1),('r',-1)):
    b=rig.data.bones['upperarm_'+side]
    axis=(b.tail_local-b.head_local).normalized()
    def choose(v):
        if sign*v.co.x<.175:return False
        d=v.co-b.head_local
        L=d.dot(axis);t=L/b.length
        return .29<t<.626 and (d-axis*L).length<.074
    arm.append([p.index for p in shirt.data.polygons if all(choose(shirt.data.vertices[i])for i in p.vertices)])
anim=rig.animation_data
report={}
for track in anim.nla_tracks:
    strip=track.strips[0]
    anim.action=strip.action;anim.action_slot=strip.action_slot
    rows=[]
    for key in range(0,int(strip.action_frame_end)+1,5):
        scene.frame_set(key)
        graph=bpy.context.evaluated_depsgraph_get()
        body=BVHTree.FromObject(skin,graph)
        mesh=shirt.evaluated_get(graph).data
        positions=[v.co.copy() for v in mesh.vertices]
        counts=[]
        for ids in arm:
            cloth=BVHTree.FromPolygons(positions,[mesh.polygons[i].vertices[:] for i in ids])
            counts.append(len(body.overlap(cloth)))
        rows.append(counts)
    report[strip.action.name]=rows
    print('INTERSECTIONS',strip.action.name,max(rows),sum(map(sum,rows)),flush=True)
(work/'contacts'/('sleeves'+('-pre' if source.parent.name=='People' else '')+'.json')).write_text(json.dumps(report))

