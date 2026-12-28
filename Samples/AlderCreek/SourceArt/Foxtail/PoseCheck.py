"""Measure skinned hand contacts on the actual meshes, in metres. Optional Cycles closeups."""
from pathlib import Path
import sys, json, argparse, statistics
import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

parser=argparse.ArgumentParser()
parser.add_argument('--source',required=True,type=Path)
parser.add_argument('--output',required=True,type=Path)
parser.add_argument('--preview',action='store_true')
args=parser.parse_args(sys.argv[sys.argv.index('--')+1:])
out=args.output.resolve()
out.mkdir(parents=True,exist_ok=True)


def preview(name,center):
    scene=bpy.context.scene
    for o in scene.objects:
        if o.type=='LIGHT':
            o.hide_render=True
    scene.render.engine='CYCLES'
    scene.cycles.device='CPU'
    scene.cycles.samples=8
    scene.cycles.use_denoising=True
    scene.render.resolution_x,scene.render.resolution_y,scene.render.resolution_percentage=840,540,100
    scene.view_settings.view_transform='AgX'
    scene.view_settings.exposure=0
    if not scene.world:
        scene.world=bpy.data.worlds.new('Studio world')
    scene.world.use_nodes=False
    scene.world.color=(.342,.349,.406)
    for i,delta in enumerate([(-1,-.62,1.18),(.47,-.54,-.87)]):
        lamp=bpy.data.lights.new('Fill','AREA')
        lamp.size=1.23
        lamp.energy=(38,12)[i]
        o=bpy.data.objects.new('Fill',lamp)
        scene.collection.objects.link(o)
        o.location=center+Vector(delta)
        o.rotation_euler=(center-o.location).to_track_quat('-Z','Y').to_euler()
    c=bpy.data.objects.new('Contact',bpy.data.cameras.new('Portrait'))
    scene.collection.objects.link(c)
    c.data.lens=57
    scene.camera=c
    for i,v in enumerate([(-.26,-.78,-.104),(.418,-.65,.128)]):
        c.location=center+Vector(v)*(.85 if name=='June' else 1.02)
        c.rotation_euler=(center-c.location).to_track_quat('-Z','Y').to_euler()
        scene.render.image_settings.file_format='PNG'
        scene.render.filepath=str(out/(name+'-'+str(i)+'.png'))
        bpy.ops.render.render(write_still=True)


data={}
for name,role in [('Nora','ServeTray'),('June','FramePhotograph')]:
    path=args.source.resolve()/(name+'.blend')
    bpy.ops.wm.open_mainfile(filepath=str(path),load_ui=False,use_scripts=False)
    objects=bpy.data.collections['Export'].all_objects
    rig=next(o for o in objects if o.type=='ARMATURE')
    prop,skin=[next(o for o in objects if o.get('antId','').endswith('.'+k))for k in ('job-prop','skin')]
    sets={}
    for side in ('r','l'):
        finger={g.index for g in skin.vertex_groups if g.name.endswith('_'+side) and
                g.name.startswith(('hand','thumb','pinky','ring','index','middle'))}
        sets[side]=[v.index for v in skin.data.vertices if sum(g.weight for g in v.groups if g.group in finger)>.81]
    results=data[name]={}
    for tr in rig.animation_data.nla_tracks:
        strip=tr.strips[0]
        rig.animation_data.action=strip.action
        rig.animation_data.action_slot=strip.action_slot
        frames=results[tr.name]=[]
        for n in sorted(set(range(0,round(strip.action_frame_end)+1,6))|{round(strip.action_frame_end)}):
            bpy.context.scene.frame_set(n)
            dg=bpy.context.evaluated_depsgraph_get()
            obj=prop.evaluated_get(dg)
            glove=skin.evaluated_get(dg)
            ps=[v.co.copy() for v in obj.data.vertices]
            middle=sum((Vector([func(p[i] for p in ps) for i in range(3)]) for func in (min,max)),Vector())*.5
            if n==30 and tr.name==role and args.preview:
                preview(name,middle)
            bvh=BVHTree.FromPolygons(ps,[f.vertices[:] for f in obj.data.polygons])
            frame=dict(frame=n)
            for side,indices in sets.items():
                gap=[bvh.find_nearest(glove.data.vertices[i].co)[3] for i in indices]
                frame[side]=dict(minimumMm=min(gap)*1000,within3mm=sum(x<.003 for x in gap))
            if name=='Nora':
                foot=min(v.z for v in ps)
                for side,indices in sets.items():
                    below=[glove.data.vertices[i].co for i in indices]
                    frame[side]['skinAboveUndersideMm']=(max(v.z for v in below if
                        ((v.x-middle.x)/.172)**2+((v.y-middle.y)/.122)**2<1)-foot)*1000
            frames.append(frame)
        print(name,tr.name,[(side,round(max(a[side]['minimumMm'] for a in frames),3),
            min(a[side]['within3mm'] for a in frames),round(max(a[side].get('skinAboveUndersideMm',0) for a in frames),2))for side in sets],flush=True)
(out/'contact.json').write_text(json.dumps(data,indent=2))
