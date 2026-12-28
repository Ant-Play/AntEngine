from pathlib import Path
import bpy,sys,json
from mathutils import Vector
import numpy as np
w=Path(sys.argv[sys.argv.index('--')+1])
art=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(art/'People'))
from PeopleMesh import Surface
bpy.ops.wm.open_mainfile(filepath=str(w/'base/SourceArt/People/Nora.blend'),load_ui=False,use_scripts=False)
parts={o['antId'].split('.')[-1]:o for o in bpy.data.collections['Export'].all_objects if o.type=='MESH'}
skin=parts['skin']
for name in ('skin','eyeballs','fitted-coffeehouse-shirt','high-rise-indigo-denim'):
 o=parts[name]
 print('SOURCE',name,o.data.uv_layers.active.name,[m.type for m in o.modifiers],o.matrix_world[0][:])
 m=o.data.materials[0]
 for n in m.node_tree.nodes:
    if n.type=='TEX_IMAGE':print('    IMAGE', n.name,n.image.name,n.image.get('antId'))
s=Surface(skin)
eye=Surface(parts['eyeballs'])
for x in range(13,49):
    ok=[]
    for j in range(200):
        z=1.56+j*.0001
        try:
            if eye.front(.001*x,z,0).y<s.front(.001*x,z,0).y:ok.append(round(z*1000,2))
        except ValueError:continue
    if ok: print('EYE',x,min(ok),max(ok))
for x in range(0,28,3):
    d=[]
    for j in range(80):
        z=1.494+j*.00035
        d.append((round(z*1000,2),round(s.front(.001*x,z,0).y*1000,2)))
    low=min(d[:35],key=lambda p:p[1]); up=min(d[42:],key=lambda p:p[1])
    seam=max([p for p in d if low[0]<=p[0]<=up[0]],key=lambda p:p[1])
    print('LIP',x,low,seam,up)
for n in ['skin','fitted-coffeehouse-shirt','high-rise-indigo-denim']:
    o=parts[n];m=o.data
    a=np.array([tuple(v.co) for v in m.vertices])
    for z in np.arange(.71,1.70,.025):
        v=a[(abs(a[:,2]-z)<.0125)&(abs(a[:,0])<(.195 if z<1.28 else .178))]
        if v.shape[0]<3:continue
        print(n,round(z,3),np.round(v.min(0),3),np.round(v.max(0),3))
