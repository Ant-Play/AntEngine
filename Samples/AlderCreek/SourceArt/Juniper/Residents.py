"""Rebuild Juniper residents from the separate Foxtail source backup.
blender -b --factory-startup --disable-autoexec --python-exit-code 17 --python ... -- <work> <name> [...]
"""
from pathlib import Path
import sys
import bpy
here=Path(__file__).resolve().parent
art=here.parent
sys.path[:0]=[str(art/x)for x in ('Foxtail','People','Districts','StreetStudy')]+[str(art),str(art.parent),str(here)]
from Residents import Portrait
from PrepareArt import digest,write_json
from PortraitSculpt import sculpt,complexion,fibres

def save(person,source,out,original):
    bpy.context.scene.frame_set(0)
    bpy.context.view_layer.update()
    summary={o['antId']:len(o.data.vertices)for o in person.export.all_objects if o.type=='MESH'}
    assert len(summary)==sum(o.type=='MESH'for o in person.export.all_objects)
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(out),compress=True)
    assert digest(source)==original
    write_json(out.with_suffix('.json'),dict(person=person.name,before=original,after=digest(out),meshes=summary,
        joints=list(person.rig.data.bones.keys()),clips=[s.strips[0].action.name for s in person.rig.animation_data.nla_tracks]))
    print('JUNIPER_SOURCE',person.name,len(summary),sum(summary.values()),flush=True)

if __name__=='__main__':
    args=sys.argv[sys.argv.index('--')+1:]
    work=Path(args[0]);mode=args[1]
    for who in args[2:]:
        src=work/'backup/SourceArt/People'/(who+'.blend')
        out=work/('facial' if mode=='shape'else 'finishedV2')/(who+'.blend')
        cache=work/'layers'/who
        out.parent.mkdir(parents=True,exist_ok=True);cache.mkdir(parents=True,exist_ok=True)
        original=digest(src)
        file=src if mode in ('shape','all') else work/'facial'/(who+'.blend')
        assert file.resolve()!=out.resolve()
        bpy.ops.wm.open_mainfile(filepath=str(file),load_ui=False,use_scripts=False)
        bpy.context.preferences.filepaths.save_version=0
        bpy.context.preferences.filepaths.file_preview_type='NONE'
        person=Portrait(who,cache)
        if mode in ('shape','all'):
            sculpt(person)
            fibres(person)
            complexion(person)
        if mode in ('animate','all'):
            from Performance import animate
            animate(person,work)
        save(person,src,out,original)
