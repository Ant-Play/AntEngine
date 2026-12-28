"""Evaluate the deform modifiers at each 30 Hz key before exporting."""
from pathlib import Path
import bpy, sys, json, math
from mathutils import Vector
from mathutils.bvhtree import BVHTree
import numpy as np

work=Path(sys.argv[sys.argv.index('--')+1])
out=work/'contacts'
out.mkdir(exist_ok=True)
bpy.ops.wm.open_mainfile(filepath=str(work/'finishedV2/Nora.blend'),load_ui=False,use_scripts=False)
scene=bpy.context.scene
collection=bpy.data.collections['Export']
rig=next(o for o in collection.all_objects if o.type=='ARMATURE')
part={o['antId'].split('.')[-1]:o for o in collection.all_objects if o.type=='MESH'}
prop=part['job-prop']; skin=part['skin']
fingers={}
for side in ('r','l'):
    groups={g.index:g.name for g in skin.vertex_groups if g.name.endswith('_'+side) and
            g.name.startswith(('hand','thumb','index','pinky','ring','middle'))}
    fingers[side]=[v.index for v in skin.data.vertices if sum(g.weight for g in v.groups if g.group in groups)>.81]
feet=part['leather-footwear']
anim=rig.animation_data
allclips={}
for track in anim.nla_tracks:
    strip=track.strips[0]
    anim.action=strip.action;anim.action_slot=strip.action_slot
    clip=strip.action.name
    frames=allclips[clip]=[];prev={}
    for n in range(0,round(strip.action_frame_end)+1,1 if clip in ('ServeTray','WalkInPlace') else 5):
        scene.frame_set(n)
        graph=bpy.context.evaluated_depsgraph_get()
        plate=prop.evaluated_get(graph).data;body=skin.evaluated_get(graph).data
        def coords(data):
            xyz=np.empty((len(data.vertices),3),np.float32)
            data.vertices.foreach_get('co',xyz.ravel());return xyz
        v=coords(plate)
        lo=v.min(0);hi=v.max(0);middle=(lo+hi)*.5
        # Compare with the actual oval underside, lip and load.
        if n==0:
            bvh=BVHTree.FromPolygons(v.tolist(),[p.vertices[:] for p in plate.polygons])
            start=middle.copy()
        samples=coords(body)
        frame=dict(frame=n,center=middle.tolist(),bottom=float(lo[2]),foot=float(coords(feet.evaluated_get(graph).data)[:,2].min()))
        frame["rotationDegreesPerKey"]={}
        for entry in ('hand_l','hand_r','lowerarm_l','lowerarm_r','upperarm_l','upperarm_r','head'):
            q=rig.pose.bones[entry].matrix.to_quaternion()
            if entry in prev:
                frame['rotationDegreesPerKey'][entry]=round(math.degrees(2*math.acos(min(1,abs(prev[entry].dot(q))))),4)
            prev[entry]=q
        for side,rows in fingers.items():
            palm=samples[rows]
            if clip=='ServeTray' and 53<=n<=103:
                # At 90 degrees heading, local -Y points along restaurant -X.
                # Dining top extends 36 cm in front of the server, across 77 cm.
                select=palm[(palm[:,1]<-.351)&(np.abs(palm[:,0])<.385)]
                frame[side+'TableClearance']=float(select[:,2].min()-.849)if len(select)else None
            gaps=np.array([bvh.find_nearest(Vector(x))[3]for x in palm+start-middle])
            interior=palm[((palm[:,0]-middle[0])/.169)**2+((palm[:,1]-middle[1])/.117)**2<1]
            frame[side]=dict(mm=round(float(gaps.min())*1000,4),within=int((gaps<=.003).sum()),
             highestMm=round(float(interior[:,2].max()-lo[2])*1000,4)if len(interior)else None,
             min=palm.min(0).tolist(),max=palm.max(0).tolist())
        frames.append(frame)
    print(clip,'heights', min(f['bottom'] for f in frames),max(f['bottom']for f in frames),
          'contacts',[(s,min(f[s]['mm']for f in frames),max(f[s]['mm']for f in frames),
            max((f[s]['highestMm'] or -1000)for f in frames))for s in ('r','l')],flush=True)
(out/'Nora.json').write_text(json.dumps(allclips,indent=2))
