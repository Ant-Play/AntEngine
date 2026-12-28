"""Clear just the occupied place setting on the aisle end of the centre booth."""
from pathlib import Path
import sys,bpy,bmesh,json
work=Path(sys.argv[sys.argv.index('--')+1])
source=work/'backup/SourceArt/Districts/Harvest.blend'
out=work/'finishedV2/Harvest.blend'
bpy.ops.wm.open_mainfile(filepath=str(source),load_ui=False,use_scripts=False)
bpy.context.preferences.filepaths.save_version=0
bpy.context.preferences.filepaths.file_preview_type='NONE'
obj=next(o for o in bpy.data.collections['Export'].all_objects if o.get('antId')=='harvest.cafe.settings')
bm=bmesh.new()
bm.from_mesh(obj.data)
verts=set()
for v in bm.verts:
    x,y,z=obj.matrix_world@v.co
    if -3.16<x<-2.56 and abs(y-4.10)<.36 and .846<z<1.08:
        verts.add(v)
assert len(verts)>100
# Only whole connected components may be removed. The other booths retain
# the crockery and all three wall vases.
for v in verts:
    assert all(e.other_vert(v)in verts for e in v.link_edges)
count=len(bm.verts)
bmesh.ops.delete(bm,geom=list(verts),context='VERTS')
print('TABLE_SPACE',count,len(bm.verts),flush=True)
bm.to_mesh(obj.data);bm.free()
obj.data.update()
bpy.ops.wm.save_as_mainfile(filepath=str(out),compress=True)
