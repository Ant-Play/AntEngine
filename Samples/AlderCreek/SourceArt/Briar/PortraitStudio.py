"""Independent static review of the dressed character. No edits to the animation library."""
from pathlib import Path
import sys,bpy
from mathutils import Vector
from math import sin,cos,pi
w,tag,*views=sys.argv[sys.argv.index('--')+1:]
root=Path(w)
dest=root/'screens'/tag
dest.mkdir(exist_ok=True,parents=True)
path=(root/'base/SourceArt/People' if tag=='initial' else root/'built')/'Nora.blend'
bpy.ops.wm.open_mainfile(filepath=str(path),load_ui=False,use_scripts=False)
scene=bpy.context.scene
for obj in list(scene.objects):
    if obj.name not in bpy.data.collections['Export'].all_objects or obj.get('antId','').endswith('job-prop'):
        obj.hide_render=True
    if obj.type=='ARMATURE':obj.data.pose_position='REST'
if tag.startswith('static'):
    # A frozen, baked studio model. This never changes any keyed action in
    # the working character, nor is it sent to the runtime animation importer.
    from mathutils import Matrix
    for obj in list(scene.objects):
        if obj.hide_render and obj.type!='ARMATURE':
            bpy.data.objects.remove(obj,do_unlink=True)
    rig=next(o for o in scene.objects if o.type=='ARMATURE')
    rig.animation_data_clear()
    rig.data.pose_position='POSE'
    for p in rig.pose.bones:p.matrix_basis=Matrix.Identity(4)
    bpy.context.view_layer.update()
    for side,sig in [('l',1),('r',-1)]:
        flex=.156 if sig<0 else .078
        tilt=-.069 if sig<0 else .016
        offsets=[('upperarm',.476,.043),('lowerarm',.152,.214 if sig>0 else .33),
                 ('hand',-.082,.141),('thigh',flex,tilt),('foot',-flex,-tilt)]
        for i,finger in enumerate(('index','middle','ring','pinky')):
            offsets.extend([(finger+'_01',.108+.027*i,.024),
                            (finger+'_02',.207+.044*i,.051),(finger+'_03',.097,0)])
        for part,ang,front in offsets:
            p=rig.pose.bones[part+'_'+side]
            x=p.matrix.copy()
            p.matrix=Matrix.Translation(x.translation)@Matrix.Rotation(sig*ang,4,'Y')@Matrix.Rotation(front,4,'X')@Matrix.Translation(-x.translation)@x
            bpy.context.view_layer.update()
    dg=bpy.context.evaluated_depsgraph_get()
    for obj in list(scene.objects):
        if obj.type!='MESH':continue
        evaluated=obj.evaluated_get(dg)
        fresh=bpy.data.meshes.new_from_object(evaluated,preserve_all_data_layers=True,depsgraph=dg)
        matrix=evaluated.matrix_world.copy()
        obj.parent=None;obj.matrix_world=matrix;obj.animation_data_clear()
        obj.modifiers.clear()
        obj.data=fresh
        obj.vertex_groups.clear()
    bpy.data.objects.remove(rig,do_unlink=True)
    for action in list(bpy.data.actions):
        bpy.data.actions.remove(action,do_unlink=True)
    bpy.data.orphans_purge(do_recursive=True)
    # Place the lowest shoe on the zero plane in the standalone copy.
    shoe=next(o for o in scene.objects if o.get('antId','').endswith('leather-footwear'))
    floors={side:min((shoe.matrix_world@v.co).z for v in shoe.data.vertices if side*v.co.x>0)
            for side in (-1,1)}
    # Preserve the ankle contour when bringing the two soles to the same floor.
    for ob in list(scene.objects):
        if min((ob.matrix_world@Vector(v)).z for v in ob.bound_box)>.43:continue
        for vert in ob.data.vertices:
            q=ob.matrix_world@vert.co
            s=min(1,max(0,(.391-q.z)/.256))
            q.z-=floors[1 if q.x>0 else -1]*s*s*(3-2*s)
            vert.co=ob.matrix_world.inverted()@q
        ob.data.update()
    print('Shoe sole offsets',floors,flush=True)
    assert not bpy.data.actions and not bpy.data.armatures
    assert all(o.type=='MESH'for o in scene.objects)
scene.render.engine='CYCLES'
scene.cycles.device='CPU'
scene.cycles.samples=23 if 'final'in tag else 10
scene.cycles.use_denoising=True
scene.cycles.max_bounces=4
scene.cycles.transparent_max_bounces=16
scene.render.use_persistent_data=True
scene.render.resolution_percentage=100
scene.render.image_settings.file_format='PNG'
scene.render.film_transparent=False
scene.world=bpy.data.worlds.new('Dressing room')
scene.world.color=(.244,.274,.309)
scene.view_settings.view_transform='AgX'
scene.view_settings.exposure=-.3
def lamp(name,power,location,point,size,width,color):
    data=bpy.data.lights.new(name,'AREA')
    data.energy=power;data.shape='RECTANGLE';data.size=size;data.size_y=width
    data.color=color
    obj=bpy.data.objects.new(name,data)
    scene.collection.objects.link(obj)
    obj.location=location
    obj.rotation_euler=(Vector(point)-obj.location).to_track_quat('-Z','Y').to_euler()
lamp('Window',46,(-.73,-.986,2.12),(0,0,1.46),.68,1.34,(1,.91,.83))
lamp('Bounce',24,(.962,-.87,1.64),(0,0,1.43),1.115,1.36,(.827,.917,1))
lamp('Rim',54,(.61,.487,1.946),(0,0,1.48),.346,1.03,(1,.834,.622))
lamp('Below',23,(-.37,-.996,.53),(0,0,.72),.91,.65,(1,.94,.841))
cam=bpy.data.objects.new('Portrait',bpy.data.cameras.new('Portrait'))
scene.collection.objects.link(cam);scene.camera=cam
for name in (views or ['front','three','profile','figure','rear']):
    yaw,span,z,ratio={'front':(0,.343,1.537,1.05),'three':(.716,.478,1.478,1.15),
        'profile':(1.49,.337,1.557,1.08),'figure':(.242,1.876,.862,1.58),
        'side':(1.387,1.838,.859,1.51),'rear':(2.702,1.849,.863,1.5),
        'uniform':(-.308,.924,1.279,1.23),'bust':(.421,.711,1.384,1.241),'wrists':(-.561,.72,.928,.824),'shoes':(-.365,.472,.185,.83),'hair':(2.026,.438,1.538,1.06)}[name]
    target=Vector((0,-.049,z))
    dist=span*3.9
    cam.location=target+Vector((dist*sin(yaw),-dist*cos(yaw),.018))
    cam.rotation_euler=(target-cam.location).to_track_quat('-Z','Y').to_euler()
    cam.data.sensor_fit='VERTICAL'
    cam.data.lens=cam.data.sensor_height*dist/span
    scene.render.resolution_y=1072 if 'final'not in tag else 1920
    scene.render.resolution_x=round(scene.render.resolution_y/ratio)
    scene.render.filepath=str(dest/(name+'.png'))
    if name=='uniform' and tag.startswith('static'):
        scene.render.filepath='//Nora.png'
        bpy.context.preferences.filepaths.save_version=0
        delivered=root/'checked/Nora-Static.blend'
        delivered.parent.mkdir(parents=True,exist_ok=True)
        bpy.ops.wm.save_as_mainfile(filepath=str(delivered),compress=True,relative_remap=False)
        scene.render.filepath=str(dest/(name+'.png'))
    bpy.ops.render.render(write_still=True)
