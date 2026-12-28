"""Cycles clay checks for chair construction and the two sides of the machine.
Rendered in a separate scene; never used as player captures.
"""
from pathlib import Path
import sys
import bpy
from mathutils import Vector

here = Path(__file__).resolve().parent
sys.path.insert(0,str(here.parent))
from TownGeometry import area,camera


def render(work,group,destination,key,views):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    with bpy.data.libraries.load(str(work/(group+'.blend')),link=False) as (available,selected):
        selected.collections = ['Export']
    model = next(o for o in selected.collections[0].all_objects if o.get('antId')==key)
    scene.collection.objects.link(model)
    scene.render.engine='CYCLES'
    scene.cycles.device='CPU'
    scene.cycles.samples=7
    scene.cycles.max_bounces=2
    scene.cycles.use_denoising=True
    scene.render.resolution_x=880
    scene.render.resolution_y=980
    scene.render.resolution_percentage=100
    scene.render.image_settings.file_format='PNG'
    scene.world=bpy.data.worlds.new('Neutral fill')
    scene.world.color=(.31,.31,.31)
    matte=bpy.data.materials.new('Stoneware')
    matte.use_nodes=True
    bs=matte.node_tree.nodes['Principled BSDF']
    bs.inputs['Base Color'].default_value=(.52,.52,.52,1)
    bs.inputs['Roughness'].default_value=.446
    scene.view_layers[0].material_override=matte
    if group=='FountainGoods':
        bpy.ops.mesh.primitive_plane_add(size=34)
    scale=.61 if group=='Redbird' else 1.3
    target=views[0][2]
    for i,(delta,power,size) in enumerate([((-.78,-.8,1.43),42,1.31),((1.1,.3,1.2),65,.74)]):
        area('Light'+str(i),Vector(target)+Vector(delta)*scale,target,power*scale*scale,
             size*scale,(1,1,1))
    for name,eye,focus,lens in views:
        scene.camera=camera(name,eye,focus,lens)
        scene.render.filepath=str(destination/(name+'.png'))
        bpy.ops.render.render(write_still=True)


if __name__=='__main__':
    root,label=sys.argv[sys.argv.index('--')+1:]
    root=Path(root)
    destination=root/'clay'/label
    destination.mkdir(exist_ok=True,parents=True)
    render(root/'built','Redbird',destination,'redbird.counter',[
        ('motor',(2.487,4.744,1.624),(3.125,5.41,1.359),57),
        ('rear',(3.911,6.084,1.52),(3.131,5.414,1.338),63)])
    render(root/'built','FountainGoods',destination,'silver.counter.seams',[
        ('seat',(3.465,3.327,1.23),(2.09,4,.589),42),
        ('back',(.808,4.62,1.283),(2.09,4,.790),59)])
