"""Promenade extends six R23 export collections in a private authoring tree."""
from pathlib import Path
import hashlib
import json
import sys

import bpy

sys.dont_write_bytecode = True

HERE = Path(__file__).resolve().parent
ART = HERE.parent
sys.path[:0] = [str(HERE), str(ART), str(ART/'Districts'), str(ART/'SodaWorks'),
                str(ART/'Foxtail'), str(ART/'StreetStudy')]
from Surface import Surfaces
from PromenadeKit import Kit
from importlib import import_module

BUILDERS = {
    'Orpheum': ('Architecture', 'Cinema'),
    'Redbird': ('Architecture', 'Restaurant'),
    'StreetNeighbours': ('Districts', 'Shopfronts'),
    'MainStreet': ('Districts', 'Terrace'),
    'PublicRealm': ('Districts', 'Pavement'),
    'Canopy': ('Districts', 'LeafFall'),
}

def sha(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()

def make(work, maps, group):
    kind, builder = BUILDERS[group]
    src = work/'input'/(group+'.blend')
    dst = work/'Project/SourceArt'/kind/src.name
    dst.parent.mkdir(exist_ok=True, parents=True)
    if src.resolve() == dst.resolve():
        raise ValueError('Output overlaps source')
    bpy.ops.wm.open_mainfile(filepath=str(src),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = 'NONE'

    def objects():
        return {obj['antId']:obj for obj in bpy.data.collections['Export'].all_objects
                if obj.type in ('MESH','FONT')}

    catalog=objects()
    data = Kit(work, group, catalog, Surfaces(maps,work/'materials'/group))
    if any(o.get('antPromenade',False) for o in catalog.values()):
        raise ValueError('Expected the original, unrevised export library')
    import_module('Promenade.' + builder).build(data)
    if set(objects()) != set(catalog):
        raise ValueError('Unexpected object identity change')
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(dst),compress=True,relative_remap=False)
    report = dict(source=sha(src),output=sha(dst),additions=data.stats,
                  meshIds=sorted(catalog),facesAdded=sum(q['faces'] for q in data.stats.values()))
    (work/(group+'-author.json')).write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(group, len(data.stats), 'assemblies,',report['facesAdded'],'new faces',flush=True)

if __name__=='__main__':
    work, maps, *groups = sys.argv[sys.argv.index('--')+1:]
    for group in groups:
        make(Path(work).resolve(),Path(maps).resolve(), group)
