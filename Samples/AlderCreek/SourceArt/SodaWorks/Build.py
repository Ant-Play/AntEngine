"""Rebuild the two editable asset groups from their unmodified Foundry .blend sources."""
from pathlib import Path
import hashlib
import sys
import bpy

here = Path(__file__).resolve().parent
sys.path[:0] = [str(here)] + [str(here.parent/f) for f in ('.','Foxtail','Districts','StreetStudy','Juniper')]
from Finishes import Finishes

BASES = {
    'Redbird': '973c755dca897eea0b884a88c454894f4aa92b6b234088251b7474921d56b1c6',
    'FountainGoods': '57286c8b3af419bd45c20eee440cc63f35c31c7b1a4ada63d256815f2c30aae0'
}


def build(work, group):
    source = work/'base/SourceArt/Architecture'/(group+'.blend')
    if hashlib.sha256(source.read_bytes()).hexdigest()!=BASES[group]:
        raise ValueError('Expected the unmodified Foundry asset '+str(source))
    bpy.ops.wm.open_mainfile(filepath=str(source),load_ui=False)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = 'NONE'
    export = bpy.data.collections['Export']
    o = {obj['antId']:obj for obj in export.all_objects if 'antId' in obj}
    before = set(o)
    finishes = Finishes(work)
    if group=='FountainGoods':
        from Service import furnish
        furnish(o,finishes)
    elif group=='Redbird':
        from Counter import fit
        fit(o,finishes)
    bpy.context.view_layer.update()
    if before != {obj['antId'] for obj in export.all_objects if 'antId' in obj}:
        raise ValueError('Authored scene keys changed')
    for k,obj in o.items():
        if obj.type!='MESH':
            continue
        if len(obj.data.uv_layers)!=1 or obj.data.validate(clean_customdata=False):
            raise ValueError('Bad mesh or UVs '+k)
        print(k,len(obj.data.polygons),[round(v,3)for v in obj.dimensions],flush=True)
    out = work/'built'/(group+'.blend')
    out.parent.mkdir(exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(out),compress=True,relative_remap=False)


if __name__=='__main__':
    folder,*groups = sys.argv[sys.argv.index('--')+1:]
    for group in groups or BASES:
        build(Path(folder).resolve(),group)
