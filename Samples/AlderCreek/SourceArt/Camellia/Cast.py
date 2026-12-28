"""Build the Camellia styling from the dress, rig and neutral mesh in the R20 archive."""
import sys
from pathlib import Path
import bpy

here=Path(__file__).resolve().parent
art=here.parent
sys.path[:0]=[str(p)for p in (here,art/'Briar',art/'Redbird',art/'Foxtail',art/'People',art/'StreetStudy',
                 art/'Districts',art/'SodaWorks',art,art.parent)]
from Residents import Portrait
from Surface import Surfaces
from PrepareArt import digest,write_json

SOURCE='4e728e36f2ef2901faf02f11856f01635cd6b104ef30edb7f743ef8c4f05d92b'
def build(root,level):
    src=root/'base/SourceArt/People/Nora.blend'
    if digest(src)!=SOURCE:raise ValueError('Missing unmodified R20 binding')
    bpy.ops.wm.open_mainfile(filepath=str(src),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    f=Portrait('Nora',root/'layers')
    f.work.mkdir(exist_ok=True)
    f.root=root
    f.maps=Surfaces(f.work,f.work)
    def strip(*keys):
        for key in keys:
            bpy.data.objects.remove(f.parts.pop(key),do_unlink=True)
    from Visage import sculpt
    strip(*(k for k in f.parts if k.startswith(('brow-','upper-lashes-','water-margin-','mouth-recess'))))
    sculpt(f)
    if level>=2:
        strip('hollywood-waves','combed-ends')
        bpy.data.orphans_purge(do_recursive=True)
        from Silk import groom
        groom(f)
    if level>=3:
        from Pin import finish
        finish(f)
    if level>=4:
        from Contact import fit
        fit(f)
    bpy.context.view_layer.update()
    bpy.data.orphans_purge(do_recursive=True)
    counts={}
    for ob in f.export.all_objects:
        if ob.type!='MESH':continue
        if not ob.get('antId') or ob['antId']in counts or len(ob.data.uv_layers)!=1 or not ob.vertex_groups:
            raise ValueError(ob.name)
        counts[ob['antId']]=[len(ob.data.vertices),len(ob.data.loop_triangles)]
    target=root/'built/Nora.blend'
    target.parent.mkdir(exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(target),compress=True,relative_remap=False)
    record=dict(source=SOURCE,digest=digest(target),parts=counts,joints=len(f.rig.data.bones),
                clips=[x.name for x in f.rig.animation_data.nla_tracks])
    write_json(target.with_suffix('.json'),record)
    print('Character',len(counts),sum(c[1] for c in counts.values()),record['clips'],flush=True)
if __name__=='__main__':
    root,level=sys.argv[sys.argv.index('--')+1:]
    build(Path(root),int(level))
