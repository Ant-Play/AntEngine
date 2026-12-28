"""Measure the deformed shoe, including the planted foot in a translating walk."""
import bpy,json,sys
from pathlib import Path
from mathutils import Vector

work=Path(sys.argv[sys.argv.index('--')+1])
destination=work/'contacts'
destination.mkdir(exist_ok=True)
report={}
for name in ('Nora','June','Tess'):
    bpy.ops.wm.open_mainfile(filepath=str(work/'finishedV2'/(name+'.blend')),load_ui=False,use_scripts=False)
    scene=bpy.context.scene
    objects=bpy.data.collections['Export'].all_objects
    rig=next(o for o in objects if o.type=='ARMATURE')
    feet=next(o for o in objects if o.get('antId','').endswith('.leather-footwear'))
    anim=rig.animation_data
    track=next(t for t in anim.nla_tracks if t.strips[0].action.name=='WalkInPlace')
    strip=track.strips[0];anim.action=strip.action;anim.action_slot=strip.action_slot
    samples=[]
    for key in range(37):
        scene.frame_set(key)
        shoes=feet.evaluated_get(bpy.context.evaluated_depsgraph_get()).data.vertices
        contact=min(v.co.z for v in shoes)
        points=[]
        for sign in (1,-1):
            phase=(key+(18 if sign>0 else 0))%36
            # Exclude heel strike and toe-off. Only the flat, planted portion
            # should keep the full sole stationary on a moving character.
            vs=[v.co for v in shoes if v.co.x*sign>0]
            center=sum(vs,Vector())/len(vs)-Vector((0,1.05*key/30,0))
            if 4<=phase<=13:points.append([sign,phase,min(v.z for v in vs),*center])
        samples.append(dict(key=key,sole=contact,plant=points,root=rig.pose.bones['Root'].head.z))
    drift=[]
    for sign in (1,-1):
        centers=[Vector(p[3:])for f in samples for p in f['plant']if p[0]==sign]
        drift.append(max((a-b).length for a in centers for b in centers))
    item=dict(groundMm=max(abs(f['sole'])for f in samples)*1000,plantMm=max(abs(p[2])for f in samples for p in f['plant'])*1000,
        strideDriftMm=[m*1000 for m in drift],pelvisStepMm=max(abs(a['root']-b['root'])for a,b in zip(samples,samples[1:]))*1000)
    print('SHOE_CHECK',name,item,flush=True)
    report[name]=dict(**item,frames=samples)
(destination/'walk.json').write_text(json.dumps(report,indent=2))

