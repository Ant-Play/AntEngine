"""Create the editable Foundry collection from metric architectural and environment drawings."""
from pathlib import Path
import bpy
import sys
import importlib

here=Path(__file__).resolve().parent
art=here.parent
sys.path[:0]=[str(p) for p in (here,art,art.parent,art/'Foxtail',art/'Districts',art/'StreetStudy')]
from Fabrication import Finishes
from PrepareArt import write_json,digest


def make(work, packages):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    bpy.context.scene.unit_settings.system='METRIC'
    col=bpy.data.collections.new("Export")
    bpy.context.scene.collection.children.link(col)
    maps=work/'maps' if (work/'maps').is_dir() else work.parent/'silver/maps'
    palette=Finishes(maps,work/'cache/finish').metals()
    for package in packages:
        if package not in ('Commerce','Freight','Wayside','Garden','Mobility','Windows'):
            raise ValueError(package)
        importlib.import_module(package).build(col,palette)
        if package=='Mobility':
            import Motorman
            Motorman.build(col,palette,work)
    counts={obj['antId']:len(obj.data.polygons)for obj in col.all_objects}
    assert len(counts)==len(col.all_objects) and min(counts.values())>0
    target=work/'built/Foundry.blend'
    target.parent.mkdir(exist_ok=True,parents=True)
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(target),compress=True)
    write_json(target.with_suffix('.json'),dict(groups=packages,source=digest(target),polygons=counts,
                                               maps=palette.used))
    print('Built',len(counts),sum(counts.values()),flush=True)


if __name__=='__main__':
    folder,*groups=sys.argv[sys.argv.index('--')+1:]
    make(Path(folder),groups or ['Commerce'])

