"""R19. Nora at rest, using the original game's rig and clip data unchanged."""
from pathlib import Path
import sys,hashlib,json
import bpy

here=Path(__file__).resolve().parent
art=here.parent
sys.path[:0]=list(map(str,(here,art/'Foxtail',art/'People',art,art/'Districts',art/'StreetStudy',art/'SodaWorks',art/'SodaWorks/Breakfast')))
from Residents import Portrait
from Surface import Surfaces
from Head import sculpt
from PrepareArt import digest,write_json


def build(work,level):
    base=work/'base/SourceArt/People/Nora.blend'
    if digest(base)!='f8a14179196f98863da53417bde013a58a6738be29bc91e88cd05bc58c4e5f57':
        raise ValueError('R18 unmodified Nora source expected')
    bpy.ops.wm.open_mainfile(filepath=str(base),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    cache=work/'layers/Nora'
    cache.mkdir(parents=True,exist_ok=True)
    f=Portrait('Nora',cache)
    f.maps=Surfaces(cache,cache)
    f.root=work
    motions=[(track.name,[(s.action.name,len(s.action.layers))for s in track.strips])for track in f.rig.animation_data.nla_tracks]
    sculpt(f)
    if level>=1:
        from Coiffure import style
        style(f)
    if level>=2:
        from Uniform import dress
        dress(f)
    bpy.context.view_layer.update()
    check=[(track.name,[(s.action.name,len(s.action.layers))for s in track.strips])for track in f.rig.animation_data.nla_tracks]
    if check!=motions:raise ValueError('Motion data changed')
    bpy.data.orphans_purge(do_recursive=True)
    out=work/'built/Nora.blend'
    out.parent.mkdir(exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(out),compress=True,relative_remap=False)
    summary={o['antId']:len(o.data.vertices)for o in f.export.all_objects if o.type=='MESH'}
    write_json(out.with_suffix('.report.json'),dict(source=digest(base),result=digest(out),guide=digest(here/'NoraGuide.png'),objects=summary,bones=len(f.rig.data.bones),tracks=motions))
    print('Sculpted',len(summary),'objects',sum(summary.values()),'vertices',flush=True)

if __name__=='__main__':
    work,*args=sys.argv[sys.argv.index('--')+1:]
    build(Path(work),int(args[0]) if args else 2)
