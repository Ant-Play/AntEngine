"""R20. Sculpt from the dressed Nora source, keeping the original rig and scene identity."""
from pathlib import Path
import bpy,sys
here=Path(__file__).resolve().parent
art=here.parent
sys.path[:0]=[str(p)for p in (here, art/'Redbird',art/'Foxtail',art/'People',art/'StreetStudy',
                             art/'Districts',art/'SodaWorks',art,art.parent)]
from Residents import Portrait
from Surface import Surfaces
from PrepareArt import digest,write_json

def discard(f,keys):
    for k in keys:
        ob=f.parts.pop(k)
        bpy.data.objects.remove(ob,do_unlink=True)

def build(root,stage):
    source=root/'base/SourceArt/People/Nora.blend'
    if digest(source)!='7a0c0b00bdd98d685062bb304d16bd4762bb73f57b295cc5dd60715e2a706493':
        raise ValueError('Use the unedited R19 model as the modelling input')
    bpy.ops.wm.open_mainfile(filepath=str(source),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    maps=root/'layers'
    maps.mkdir(exist_ok=True)
    f=Portrait('Nora',maps)
    f.maps=Surfaces(maps,maps)
    f.root=root
    marker=[(m.name,len(m.strips)) for m in f.rig.animation_data.nla_tracks]
    if stage>=1:
        discard(f,[k for k in f.parts if k.startswith(('eyebrow-','soft-lower-','silk-upper-','labial-shadow'))])
        from Features import model
        model(f)
    if stage>=2:
        discard(f,['salon','spun-blonde'])
        from Waves import style
        style(f)
    if stage>=3:
        from Fitting import tailoring
        tailoring(f)
    if stage>=4:
        from Contact import fit
        fit(f)
    if marker!=[(m.name,len(m.strips)) for m in f.rig.animation_data.nla_tracks]:raise ValueError('Action list changed')
    bpy.context.view_layer.update()
    bpy.data.orphans_purge(do_recursive=True)
    counts={}
    for o in f.export.all_objects:
        if o.type!='MESH':continue
        if len(o.data.uv_layers)!=1 or not o.vertex_groups or o.get('antId')in counts:
            raise ValueError(o.name)
        counts[o['antId']]=[len(o.data.vertices),len(o.data.loop_triangles)]
    dest=root/'built/Nora.blend'
    dest.parent.mkdir(exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(dest),compress=True,relative_remap=False)
    write_json(dest.with_suffix('.json'),dict(objects=counts,source=digest(source),out=digest(dest),
                   bones=len(f.rig.data.bones),tracks=marker))
    print('Export',len(counts),'parts',sum(t[1] for t in counts.values()),'triangles')
if __name__=='__main__':
    root,stage=sys.argv[sys.argv.index('--')+1:]
    build(Path(root),int(stage))
