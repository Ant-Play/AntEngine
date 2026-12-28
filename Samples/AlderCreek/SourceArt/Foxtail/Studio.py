"""A fixed neutral stage with grazing light strips to inspect body curvature."""
import bpy,sys,math,json
from mathutils import Vector
from pathlib import Path
here=Path(__file__).resolve().parent
sys.path[:0]=[str(here),str(here.parent),str(here.parent/'Districts')]
from TownMaterials import Palette
import Coupe
args=sys.argv[sys.argv.index('--')+1:]
folder=Path(args[0]).resolve()
folder.mkdir(exist_ok=True,parents=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
sc=bpy.context.scene
sc.unit_settings.system='METRIC'
pal=Palette(folder/'maps')
f=Coupe.finish(pal,False)
objects=[]
for kind in ['body','optics']:
    p,contact=Coupe.build(kind,f)
    for low,high in contact:
        for i in range(low,high):
            x,y,z=p.vertices[i]
            p.vertices[i]=x,y,max(.008,z)
    obj=p.finish(sc.collection,virtual=True)
    objects.append(obj)
    print(kind,len(obj.data.vertices),len(obj.data.polygons),flush=True)
sc.world=bpy.data.worlds.new('Softbox')
sc.world.color=(.151,.166,.192)
bpy.ops.mesh.primitive_plane_add(size=200,location=(0,0,.007))
bpy.context.active_object.data.materials.append(pal.plain('Linoleum',(.133,.134,.133),.52))
def light(pos,width,height,power,color):
    ls=bpy.data.lights.new('Softbox','AREA')
    ls.energy=power;ls.shape='RECTANGLE';ls.size=width;ls.size_y=height;ls.color=color
    ob=bpy.data.objects.new('Softbox',ls)
    sc.collection.objects.link(ob);ob.location=pos
    ob.rotation_euler=(Vector((0,0,.6))-ob.location).to_track_quat('-Z','Y').to_euler()
for row in [((0,3.1,4.11),7,.71,390,(1.,.937,.827)),((-2,-2,2.78),5,.6,478,(.774,.85,1.)),
            ((5.1,1.52,2.47),1.13,2.086,285,(1.,.92,.866)),((-3.8,2.71,1.78),.4,2.45,137,(.917,.982,1.))]:
    light(*row)
camera=bpy.data.objects.new('Studio',bpy.data.cameras.new('Studio'))
sc.camera=camera;sc.collection.objects.link(camera)
sc.render.engine='CYCLES';sc.cycles.device='CPU';sc.cycles.samples=10
sc.cycles.max_bounces=5;sc.cycles.transparent_max_bounces=9
sc.cycles.use_denoising=True;sc.render.resolution_x=1152;sc.render.resolution_y=648
sc.render.resolution_percentage=100;sc.view_settings.view_transform='AgX'
sc.render.use_persistent_data=True
sc.render.image_settings.file_format='PNG'
sc.render.film_transparent=False
def view(key,eye,target,lens):
    camera.location=eye;camera.data.lens=lens
    camera.rotation_euler=(Vector(target)-camera.location).to_track_quat('-Z','Y').to_euler()
    sc.render.filepath=str(folder/(key+'.png'))
    bpy.ops.render.render(write_still=True)
views={'front':((5.68,4.31,1.631),(.306,0,.698),49),'profile':((.76,8.62,1.042),(0,0,.691),54),
       'rear':((-5.82,4.491,1.723),(-.131,0,.747),48),'lamp':((3.41,1.12,.816),(2.319,.51,.59),57),
       'glass':((2.039,2.751,1.83),(.101,.23,.923),56),'wheel':((1.86,2.643,.617),(1.411,.76,.414),56)}
for key in args[1:] or ['front','profile','rear']:
    if key=='clay':
        material=pal.plain("Neutral clay",(.321,.323,.335),.335,.14)
        for ob in objects:
            for i,mat in enumerate(ob.data.materials):
                if mat not in [f.glass,f.sideglass,f.lens]:ob.data.materials[i]=material
        view(key,*views['front'])
    else:view(key,*views[key])
