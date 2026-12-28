"""Parlor production pass on the unmodified R17 Counter Service sources."""
import hashlib
import json
from pathlib import Path
import sys
import bpy

here=Path(__file__).resolve().parent
art=here.parent
sys.path[:0]=[str(p) for p in (here,art/'SodaWorks/Breakfast',art/'SodaWorks',art,art/'StreetStudy',art/'Districts',art/'Foxtail')]
from Breakfast import Workshop,export_occlusion
from Room import restore
from Serving import dress

def produce(work,name):
    src=work/'base/SourceArt/Architecture'/(name+'.blend')
    receipt=json.loads((work/'base/SourceArt/Published/manifest.json').read_bytes())['Assets'][name]
    if hashlib.sha256(src.read_bytes()).hexdigest()!=receipt['blendSHA256']:
        raise ValueError('Source no longer matches R17 '+str(src))
    bpy.ops.wm.open_mainfile(filepath=str(src),load_ui=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    collection=bpy.data.collections['Export']
    if bpy.context.scene.get('parlorRevision'):
        raise ValueError('Already upgraded')
    objects={ob.get('antId'):ob for ob in collection.all_objects if ob.get('antId')}
    f=Workshop(work)
    modified=(restore if name=='Redbird' else dress)(objects,f)
    bpy.context.view_layer.update()
    for key in modified:
        m=objects[key].data
        if len(m.uv_layers)!=1 or m.validate(clean_customdata=False):
            raise ValueError('Check mesh and UVs in '+key)
    if set(objects)!={ob['antId']for ob in collection.all_objects if 'antId'in ob}:
        raise ValueError('Changed static mesh identity')
    assigned=export_occlusion([objects[key] for key in modified])
    target=work/'built'/(name+'.blend')
    target.parent.mkdir(exist_ok=True)
    bpy.context.scene['parlorRevision']=18
    target.with_suffix('.changes.json').write_text(json.dumps(dict(objects=modified,occlusion=assigned),indent=2))
    bpy.ops.wm.save_as_mainfile(filepath=str(target),compress=True,relative_remap=False)

if __name__=='__main__':
    work,*names=sys.argv[sys.argv.index('--')+1:]
    for n in names or ('FountainGoods','Redbird'):
        produce(Path(work),n)
