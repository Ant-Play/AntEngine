"""Inspect editable bind meshes and coverage for the Redbird art pass."""
import sys,bpy,json
from pathlib import Path
from mathutils import Vector
import numpy as np
w=Path(sys.argv[sys.argv.index('--')+1])
assets=w/'base/SourceArt'
art=Path(__file__).resolve().parents[1]
sys.path[:0]=list(map(str,[art/'People',art/'Foxtail',art,art/'Districts',art/'StreetStudy']))
from PeopleMesh import Surface
for name in ('Nora','Redbird','FountainGoods','Dressing','Harvest'):
    src=assets/('People' if name=='Nora' else 'Districts' if name=='Harvest' else 'Architecture')/(name+'.blend')
    bpy.ops.wm.open_mainfile(filepath=str(src),load_ui=False,use_scripts=False)
    report={}
    for ob in bpy.data.collections['Export'].all_objects:
        if ob.type=='ARMATURE':
            print('BONES',list(ob.data.bones.keys()))
            print('ORIGIN',[(b.name,[round(x,5)for x in b.head_local])for b in ob.data.bones if b.name in ('gaze_l','gaze_r','head','neck','jaw','spine1','pelvis')])
            continue
        if ob.type!='MESH':continue
        k=ob.get('antId',ob.name)
        if name=='Dressing'and 'redbird'not in k:continue
        if name=='Harvest' and 'cafe'not in k:continue
        a=np.empty(len(ob.data.vertices)*3,np.float32)
        ob.data.vertices.foreach_get('co',a);a=a.reshape(-1,3)
        mats=[m.name for m in ob.data.materials]
        report[k]=dict(name=ob.name,loc=list(ob.location),dims=list(ob.dimensions),bounds=[a.min(0).tolist(),a.max(0).tolist()],materials=mats,
            style=[m.type for m in ob.modifiers],verts=len(a),tris=len(ob.data.loop_triangles))
        print(k,len(a),np.round(a.min(0),3),np.round(a.max(0),3),mats[:3])
        if k.endswith('.skin') and name=='Nora':
            np.save(w/'skin.npy',a)
            face=Surface(ob)
            for z in np.arange(1.438,1.705,.004):
                r=[]
                for x in (0,.01,.02,.025,.03,.035,.04,.045,.05,.06,.066,.07):
                    try:r.append(round(face.front(x,z,0).y*1000,2))
                    except:r.append(None)
                print('PROFILE',round(1000*z),r)
    (w/(name+'.json')).write_text(json.dumps(report,indent=1))
