"""Inspect and export the self-contained, frozen (mesh-only) model for DCC review."""
from pathlib import Path
import bpy,sys,json
from mathutils import Vector
root=Path(sys.argv[sys.argv.index('--')+1])
d=root/'checked'
bpy.ops.wm.open_mainfile(filepath=str(d/'Nora-Static.blend'),load_ui=False,use_scripts=False)
objects=[o for o in bpy.context.scene.objects if o.type=='MESH']
assert not bpy.data.actions and not bpy.data.armatures and len(objects)>15
for obj in objects:
    assert not obj.modifiers and obj.animation_data is None
    assert not obj.parent and len(obj.data.uv_layers)==1
    assert not obj.get('antId','').endswith('job-prop')
images=[m for m in bpy.data.images if m.type=='IMAGE' and m.source=='FILE' and m.users]
assert images and all(m.packed_file for m in images)
points=[o.matrix_world@Vector(q)for o in objects for q in o.bound_box]
heights=[v.z for v in points]
assert 1.61<max(heights)<1.87 and -.016<min(heights)<.022
print('Model',len(objects),'separate sections,',len(images),'packed images',min(heights),max(heights),flush=True)
# Blender's tangent generator only accepts triangles and quads. Split cap
# polygons in the transient export copy, leaving the editable source intact.
import bmesh
for ob in objects:
    if not any(p.loop_total>4 for p in ob.data.polygons):continue
    bm=bmesh.new()
    bm.from_mesh(ob.data)
    bmesh.ops.triangulate(bm,faces=[f for f in bm.faces if len(f.verts)>4])
    bm.to_mesh(ob.data)
    bm.free()
    ob.data.update()
result=bpy.ops.export_scene.gltf(filepath=str(d/'Nora-Static.glb'),export_format='GLB',export_cameras=False,
    export_lights=False,export_animations=False,export_skins=False,export_morph=False,
    export_tangents=True,export_texcoords=True,export_normals=True,export_materials='EXPORT',export_extras=True)
if 'FINISHED' not in result:raise RuntimeError(result)
(d/'static.json').write_text(json.dumps(dict(parts=len(objects),images=len(images),
    minZ=min(heights),maxZ=max(heights),vertices=sum(len(o.data.vertices)for o in objects),
    triangles=sum(len(o.data.loop_triangles)for o in objects),skeletons=0,actions=0),indent=2))
