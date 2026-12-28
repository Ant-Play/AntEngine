"""Rebuild the street or outskirts on an independent copy of the previous author file."""
import bpy,sys
from pathlib import Path
here=Path(__file__).resolve().parent
art=here.parent
sys.path[:0]=[str(x)for x in (here,art/'Foxtail',art,art/'Districts',art/'StreetStudy',art.parent)]
from PrepareArt import ASSETS,digest,write_json
from Rebuild import members
from TownMaterials import Palette


def build(work,group,passes):
    name=group+'.blend'
    source=work/'backup/SourceArt'/ASSETS[group]/name
    output=work/'finishedV2'/name
    output.parent.mkdir(parents=True,exist_ok=True)
    assert output.resolve()!=source.resolve()
    original=digest(source)
    bpy.ops.wm.open_mainfile(filepath=str(source),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    export=bpy.data.collections['Export']
    before=members(export)
    original_counts={k:len(o.data.vertices) for k,o in before.items() if o.type=='MESH'}
    palette=Palette(work/'block/textures'/group)
    palette.materials.update({m.name:m for m in bpy.data.materials})
    for name in passes:
        import importlib
        if name not in ('Bakehouse','Motors','Trade','Kinetoscope','Silviculture','Uplands'):raise ValueError(name)
        importlib.import_module(name).build(group,export,before,palette,work)
    bpy.context.view_layer.update()
    current=members(export)
    assert before.keys()<=current.keys()
    if set(current)-set(before):
        if group=='Canopy':assert all('.zone.'in k for k in set(current)-set(before))
        elif group=='Orpheum':assert all(k.startswith('orpheum.theatre.')for k in set(current)-set(before))
        else:raise ValueError('Unexpected exported objects')
    sizes={}
    for k,ob in current.items():
        if ob.type!='MESH':continue
        if not ob.data.uv_layers or not ob.data.polygons:raise ValueError(k)
        n=len(ob.data.vertices)
        if n!=original_counts.get(k,0):
            sizes[k]=dict(before=original_counts.get(k,0),after=n)
            if n<4:raise ValueError('Empty source '+k)
    if not sizes:raise ValueError(group+' was not modified')
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(output),compress=True)
    assert digest(source)==original
    write_json(output.with_suffix('.json'),dict(group=group,before=original,after=digest(output),passes=passes,
        exported=len(current),changed=sizes))
    print('JUNIPER',group, list(sizes),output.stat().st_size,flush=True)


if __name__=='__main__':
    work,passes,*groups=sys.argv[sys.argv.index('--')+1:]
    for group in groups:build(Path(work),group,passes.split(','))

