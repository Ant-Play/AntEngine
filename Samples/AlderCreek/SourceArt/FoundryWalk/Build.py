"""Apply R25 architectural detailing to clean, archived R24 Blender collections."""
from pathlib import Path
from importlib import import_module
import hashlib
import json
import sys
import bpy

sys.dont_write_bytecode = True
HERE=Path(__file__).resolve().parent
ART=HERE.parent
sys.path[:0]=[str(HERE),str(ART),str(ART/'Districts'),str(ART/'SodaWorks'),
              str(ART/'Foxtail'),str(ART/'StreetStudy'),str(ART/'Promenade')]
from PromenadeKit import Kit
from Surface import Surfaces
from Finishes import finish_materials


class Workshop(Kit):
    def paint(self,key,*args,**kwargs):
        if key in self.materials:
            return self.materials[key]
        # Reuse existing paints to keep material sections contiguous.
        prior=bpy.data.materials.get('Promenade '+key)
        if key!='screen print' and prior and prior.get('antId','').startswith('promenade.'):
            self.materials[key]=prior
            return prior
        m=super().paint(key,*args,**kwargs)
        m.name='Walk '+key
        m['antId']='walk.'+self.group.lower()+'.'+key.replace(' ','.')
        return m

    def printed(self,name):
        super().printed(name)
        image=next(n.image for n in self.ink.node_tree.nodes if n.type=='TEX_IMAGE')
        image.name='Walk '+name
        image['antId']='walk.'+self.group.lower()+'.prints.'+name
        image.filepath_raw='//FoundryWalk/'+name+'.png'

    def finish(self,key,p,replace=False):
        old=self.objects[key].get('antPromenade',False)
        super().finish(key,p,replace)
        o=self.objects[key]
        if not old:del o['antPromenade']
        o['antFoundryWalk']=True


BUILDERS={'StreetNeighbours':'South','MainStreet':'North','PublicRealm':'Kerb','Orpheum':'Arcade','Redbird':'Diner'}


def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()


def build(work,maps,group):
    src=work/'input'/(group+'.blend')
    folder='Architecture' if group in ('Redbird','Orpheum') else 'Districts'
    dst=work/'Project/SourceArt'/folder/src.name
    dst.parent.mkdir(parents=True,exist_ok=True)
    if src.resolve()==dst.resolve():raise ValueError(src)
    bpy.ops.wm.open_mainfile(filepath=str(src),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    def objects():
        return {o['antId']:o for o in bpy.data.collections['Export'].all_objects if o.type in ('FONT','MESH')}
    catalog=objects()
    if any(o.get('antFoundryWalk') for o in catalog.values()):raise ValueError('Expected R24 sources')
    k=Workshop(work,group,catalog,Surfaces(maps,work/'materials'))
    import_module('FoundryWalk.'+BUILDERS[group]).build(k)
    edited=finish_materials(k)
    if set(catalog)!=set(objects()):raise ValueError('Collection membership changed')
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(dst),compress=True,relative_remap=False)
    report=dict(source=sha(src),output=sha(dst),additions=k.stats,materials=edited,meshIds=sorted(catalog),
                facesAdded=sum(x['faces'] for x in k.stats.values()))
    (work/(group+'-author.json')).write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(group,len(k.stats),'assemblies',len(edited),'materials',report['facesAdded'],'faces',flush=True)


if __name__=='__main__':
    work,maps,*groups=sys.argv[sys.argv.index('--')+1:]
    for group in groups:build(Path(work).resolve(),Path(maps).resolve(),group)
