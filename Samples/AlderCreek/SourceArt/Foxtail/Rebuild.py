"""Rebuild a working copy in isolation and verify that all original exported IDs survived."""
import argparse,sys,json,hashlib
from pathlib import Path
import bpy

HERE=Path(__file__).resolve().parent
ART=HERE.parent
sys.path[:0]=[str(x) for x in (HERE,ART,ART/'Districts',ART/'StreetStudy',ART.parent)]
from TownMaterials import Palette
from PrepareArt import ASSETS,write_json,digest
from Surface import Surfaces

def members(group):
    objects=[x for x in group.all_objects if x.type in {'MESH','FONT'}]
    result={x["antId"]:x for x in objects}
    if len(result)!=len(objects):raise ValueError('Duplicate exported identity')
    return result

def process(args,group):
    root=args.work.resolve()
    name=group+'.blend'
    originals=args.originals.resolve()
    original=(originals/ASSETS[group]/name).resolve(strict=True)
    if not original.is_relative_to(originals):raise ValueError(str(original))
    out=(root/'finishedV2'/name).resolve()
    if out==original or not out.is_relative_to(root):raise ValueError('Refuse to replace author input')
    out.parent.mkdir(exist_ok=True,parents=True)
    bpy.ops.wm.open_mainfile(filepath=str(original),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    before=digest(original)
    export=bpy.data.collections["Export"]
    old=members(export)
    keys=set(old)
    pal=Palette(root/'detail')
    maps=Surfaces(args.maps,root/'cache'/'surfaces')
    if group in ('MainStreet','ShopGoods'):
        from Coupe import install
        install(export,pal,group)
    hooks=args.passes
    for module in hooks:
        if module not in ('Buildings','Finish','TreesAndFields','Residents','Life'):
            raise ValueError('Unknown art pass')
        import importlib
        importlib.import_module(module).build(group,export,members(export),pal,maps)
    bpy.context.view_layer.update()
    now=members(export)
    if set(now)!=keys:raise ValueError(str(keys^set(now)))
    details=[]
    for key,ob in now.items():
        if ob.type!='MESH':continue
        if len(ob.data.polygons)==0 or not ob.data.uv_layers:raise ValueError(key)
        bounds=[[round(fn(a[axis] for a in ob.bound_box),6) for axis in range(3)] for fn in (min,max)]
        details.append(dict(key=key,vertices=len(ob.data.vertices),polygons=len(ob.data.polygons),bounds=bounds))
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(out),compress=True)
    if before!=digest(original):raise RuntimeError("Author file changed during rebuild")
    write_json(out.with_suffix('.json'),dict(group=group,before=before,after=digest(out),passes=hooks,meshes=details))
    print('Checked and saved',group,len(now),out.stat().st_size,flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--originals',required=True,type=Path)
    p.add_argument('--work',type=Path,required=True)
    p.add_argument('--maps',type=Path,required=True)
    p.add_argument('--passes',type=lambda v:v.split(','),default=[])
    p.add_argument('groups',nargs='+')
    args=p.parse_args(sys.argv[sys.argv.index('--')+1:])
    for g in args.groups:process(args,g)
