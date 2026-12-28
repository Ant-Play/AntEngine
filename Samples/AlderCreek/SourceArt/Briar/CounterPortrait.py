"""Physical studio-light review in a copy of the Redbird room, separate from the real-time captures."""
from pathlib import Path
import sys,math
import bpy
from mathutils import Vector,Matrix
directory,label,*frames=sys.argv[sys.argv.index('--')+1:]
root=Path(directory)
art=Path(__file__).resolve().parent.parent
target=root/'screens'/label
target.mkdir(exist_ok=True,parents=True)
bpy.ops.wm.open_mainfile(filepath=str(root/'checked/Nora-Static.blend'),load_ui=False,use_scripts=False)
scene=bpy.context.scene
for ob in list(scene.objects):
    if ob.type=='LIGHT':bpy.data.objects.remove(ob,do_unlink=True)
    elif ob.type=='MESH':
        ob.matrix_world=Matrix.Translation(Vector((.588,2.651,.002)))@ob.matrix_world
scene.render.engine='CYCLES'
scene.cycles.device='CPU'
scene.cycles.samples=30 if label=='counter'else 8
scene.cycles.max_bounces=5;scene.cycles.transparent_max_bounces=14
scene.cycles.use_denoising=True
scene.render.resolution_percentage=100
scene.render.use_persistent_data=True
scene.view_settings.view_transform='AgX'
scene.view_settings.look='AgX - Medium High Contrast'
scene.view_settings.exposure=-.74
scene.world.color=(.237,.241,.26)
room=bpy.data.collections.new('Diner')
scene.collection.children.link(room)
for g,query in [('Redbird',('redbird.',)),('Dressing',('room.redbird.',)),('FountainGoods',('silver.counter.',)),('Harvest',('harvest.cafe.',))]:
    src=art/('Districts'if g=='Harvest'else 'Architecture')/(g+'.blend')
    with bpy.data.libraries.load(str(src),link=False)as (prev,new):
        new.collections=['Export']
    for o in list(new.collections[0].all_objects):
        if o.type in ('MESH','FONT')and o.get('antId','').startswith(query):
            room.objects.link(o)
            o.hide_render=False
assert len(room.objects)>22,len(room.objects)
print('Room assemblies',len(room.objects),flush=True)
def light(name,location,aim,power,c,size,height):
    data=bpy.data.lights.new(name,'AREA')
    data.energy=power;data.color=c
    data.shape='RECTANGLE';data.size=size;data.size_y=height
    ob=bpy.data.objects.new(name,data)
    room.objects.link(ob)
    ob.location=location;ob.rotation_euler=(Vector(aim)-ob.location).to_track_quat('-Z','Y').to_euler()
p=(.588,2.53,1.53)
light('Street window',(-.493,1.36,2.279),p,66,(1,.921,.851),1.01,1.25)
light('Front window card',(1.32,1.641,1.846),p,18,(.714,.84,1),.39,.657)
light('Counter glow',(1.722,3.153,2.295),p,55,(1,.684,.395),.21,.96)
light('Warm return',(-.539,3.318,1.87),p,26,(1,.724,.511),.45,1.08)
light('Refill',(.331,1.798,.76),p,5,(1,.763,.676),.52,.37)
for y in (1.6,4.1,6.6):
    for x in (-3.77,2.17):light('Pendant',(x,y,2.449),(x,y,.71),39,(1,.588,.293),.336,.336)
    light('Soda strip',(4.711,y,1.889),(4.611,y,.92),8.1,(1,.695,.398),.137,1.536)
for x in (-2.818,-1.764,-.71):
    light('Specials',(x,7.324,2.668),(x,7.63,1.914),5.0,(1,.568,.282),.669,.083)
light('Clerestory',(-1.326,.321,2.211),(-2.54,4.325,1.987),39,(.67,.826,1),3.6,1.05)
cam=scene.camera
cam.data.sensor_fit='VERTICAL'
cam.data.dof.use_dof=True
cam.data.dof.aperture_blades=9
for name in frames:
    angle,span,z,dist,ratio,stop={
        'head':(.36,.512,1.483,1.236,.867,3.9),
        'window':(-.382,.744,1.385,1.64,.83,3.8),
        'face':(-.136,.412,1.519,1.128,1.251,4.1),
        'counter':(-.43,1.104,1.164,2.72,1.46,3.2),
    }[name]
    at=Vector((.588,2.594,z))
    cam.location=at+Vector((dist*math.sin(angle),-dist*math.cos(angle),1.579-z))
    cam.rotation_euler=(at-cam.location).to_track_quat('-Z','Y').to_euler()
    cam.data.lens=cam.data.sensor_height*dist/span
    cam.data.dof.aperture_fstop=stop
    focus=Vector((.588+.024*(1 if angle>0 else -1),2.522,1.568))
    cam.data.dof.focus_distance=(focus-cam.location).dot((at-cam.location).normalized())
    scene.render.resolution_y=1680 if label=='counter'else 822
    scene.render.resolution_x=round(scene.render.resolution_y*ratio)
    scene.render.filepath=str(target/(name+'.png'))
    bpy.ops.render.render(write_still=True)
