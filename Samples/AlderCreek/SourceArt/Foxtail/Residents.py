"""Close portrait, fabrics and performance polish for the existing editable people."""
import argparse
from pathlib import Path
import random
from math import cos, sin, pi, tau, exp, sqrt
import sys
import bpy
import numpy as np
from mathutils import Vector, Quaternion

ART = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(x) for x in (ART/'Foxtail', ART, ART/'People', ART/'Districts', ART/'StreetStudy', ART.parent)]
from TownMaterials import png
from PeopleMesh import Surface, bind_skin, make_object, material, tube_mesh
from PeopleSurface import packed, add_roughness, roughness_rgb, add_normal, normal_encode, slopes, average3
from ResidentFeatures import refine_quads, smooth
from PrepareArt import digest, write_json

Z = Vector((0,0,1))
FRONT = Vector((0,-1,0))


def ocular_image(name, path, seed):
    """Millimetre coordinates in the frontal projection. Specular reflections are lit in engine."""
    x,z = np.meshgrid(*[np.linspace(-17,17,768,dtype=np.float32)]*2)
    radius, tone, iris, pupil = {
        'Nora':(5.28, (.412,.343,.286), (.072,.027,.011), 2.18),
        'June':(5.23, (.35,.304,.276), (.083,.035,.021), 2.01),
        'Tess':(5.75, (.531,.488,.441), (.108,.182,.129), 2.26),
    }[name]
    r = np.hypot(x,z)
    angle = np.arctan2(z,x)
    rng = np.random.default_rng(seed)
    stroma = np.zeros_like(angle)
    for n,weight in ((38,.35),(103,.27),(180,.27),(251,.23),(535,.14)):
        knots = rng.uniform(-1,1,n)
        a = n*(angle/tau+.5+.0012*np.sin(15*angle+r))
        stroma += weight*knots[np.floor(a).astype(int)%n]
    crypts = np.cos(12*angle+2.8*np.sin(25*angle+.8*r)+.56*r)
    core = np.exp(-((r-pupil-.64-.125*crypts)/.28)**2)
    rim = np.clip((r/radius-.74)*3.4,0,1)
    c = np.array(iris)*(1+stroma+.12*crypts+.19*np.cos(33*angle-2*r))[:,:,None]
    c += core[:,:,None]*[.064,.033,.016]
    c *= (1-.81*rim)[:,:,None]
    mask = np.clip((r-pupil+.11)/.19,0,1)
    c = c*mask[:,:,None]+(1-mask[:,:,None])*[.003,.0025,.003]
    capillary = np.exp(-np.abs(15*np.sin(22*angle+.49*r+np.sin(63*angle+r))))
    edge = np.clip((r-radius)/6,0,1)
    veins = np.array(tone)*(1-edge[:,:,None]*[.29,.53,.47])
    veins *= 1-edge[:,:,None]*capillary[:,:,None]*[.09,.31,.265]
    blend = np.clip((r-radius+.23)/.38,0,1)
    c = c*(1-blend[:,:,None])+veins*blend[:,:,None]
    # Mild occlusion by the upper lid, anchored to the eye surface.
    c *= (.95-.49*np.clip((z-.09)/3.4,0,1))[:,:,None]
    file = path/(name+'-iris.png')
    png(file,np.rint(255*np.clip(1.055*np.maximum(c,.0001)**(1/2.4)-.055,0,1)).astype(np.uint8))
    image = bpy.data.images.load(str(file),check_existing=False)
    image['antId']='alder-creek.people.'+name.lower()+'.corneal-pigment'
    image.pack()
    image.filepath_raw='//textures/'+file.name
    return image


def on_lids(eye, face, x, z):
    try:
        p = eye.front(x,z,0)
    except ValueError:
        return None
    try:
        if p.y > face.front(x,z,0).y:
            return None
    except ValueError:
        pass
    return p


class Portrait:
    def __init__(self, name, work):
        self.export=bpy.data.collections['Export']
        self.rig=next(o for o in self.export.all_objects if o.type=='ARMATURE')
        self.parts={o['antId'].split('.')[-1]:o for o in self.export.all_objects if o.type=='MESH'}
        self.name=name
        self.work=work
        self.stable='alder-creek.people.'+name.lower()
        self.seed={'Nora':176,'June':347,'Tess':132}[name]
        self.r=random.Random(self.seed)
        self.centers={k:self.rig.data.bones['gaze_'+k].head_local.copy() for k in ('l','r')}
        self.skin=self.parts['skin']
        self.uv=self.skin.data.uv_layers.active.name

    def paint(self,key,color,roughness):
        return material(key, self.stable+'.material.'+key.lower().replace(' ','-'),color,roughness)

    def strokes(self,key,items,materials,anchor,sides=4):
        if not items:
            return
        vertices, faces, uvs, slots = tube_mesh(items, sides)
        obj=make_object(key, self.stable+'.'+key.lower().replace(' ','-'),self.export,vertices,faces,uvs,materials,slots)
        obj.data.uv_layers.active.name=self.uv
        weights=[{anchor:1}] * len(vertices) if isinstance(anchor,str) else [anchor(Vector(v)) for v in vertices]
        bind_skin(obj,self.rig,weights)

    def eyes(self):
        eyes=self.parts['eyeballs']
        mat=eyes.data.materials[0]
        tree=mat.node_tree
        shader=tree.nodes.get('Principled BSDF')
        tex=next(n for n in tree.nodes if n.type=='TEX_IMAGE')
        tex.image=ocular_image(self.name,self.work,self.seed)
        tree.links.new(tex.outputs['Color'],shader.inputs['Base Color'])
        shader.inputs['Coat Weight'].default_value=.89
        shader.inputs['Coat Roughness'].default_value=.085
        shader.inputs['Roughness'].default_value=.186
        shader.inputs['Specular IOR Level'].default_value=.39
        # Remove the old inward dish across the iris and rebuild the convex cornea.
        offset={'Nora':.00674,'June':.00606,'Tess':.00739}[self.name]
        uv=eyes.data.uv_layers.active.data
        for v in eyes.data.vertices:
            p=v.co
            c=self.centers['l' if p.x>0 else 'r']
            delta=p-c
            radial=sqrt(delta.x**2+delta.z**2)
            if delta.y<-.002 and radial<.008:
                k=1-smooth(.0044,.008,radial)
                target=c.y-offset+radial**2/.036
                p.y=p.y*(1-k)+target*k
        for i,loop in enumerate(eyes.data.loops):
            p=eyes.data.vertices[loop.vertex_index].co
            sign=1 if p.x>0 else -1
            c=self.centers['l' if sign>0 else 'r']
            uv[i].uv=(.5+(p.x-c.x+sign*.00034)/.034,.5+(p.z-c.z+.00057)/.034)
        eyes.data.update()
        # Wet rim and individual lash fans follow the measured opening. Restrict
        # the lower lid to the head and inherit blinks on the upper roots.
        lens=Surface(eyes)
        face=Surface(self.skin)
        wet=self.paint('Lid margin',(.314,.108,.093),.206)
        wet.node_tree.nodes.get('Principled BSDF').inputs['Coat Weight'].default_value=.82
        lash=self.paint('Tapered lash',(.024,.012,.008),.636)
        for hand,sign in (('l',1),('r',-1)):
            center=self.centers[hand]
            boundaries=[[],[]]
            for i in range(-66,70):
                x=center.x+i*.0002*sign
                opening=[p for j in range(-36,34) if
                         (p:=on_lids(lens,face,x,center.z+j*.0002)) is not None]
                if len(opening)>3:
                    for b,pt in enumerate((opening[0],opening[-1])):
                        boundaries[b].append(pt)
            if min(map(len,boundaries))<78:
                raise ValueError('Check eyelid clearance '+self.name+hand)
            for upper,pts in enumerate(boundaries):
                curves=[]
                centers=[]
                for i in range(2,len(pts)-2):
                    p=sum(pts[i-2:i+3],Vector())*.2+FRONT*.00014
                    centers.append(p)
                    if i%2==0 or (not upper and i%3==0) or i<len(pts)*.13:
                        continue
                    d=i/len(pts)
                    h=(.0028+.0023*d if upper else .00164)*self.r.uniform(.72,1.23)
                    direction=Vector((sign*(d-.32)*.81,-.64, .91 if upper else -.7))
                    direction.x+=self.r.uniform(-.14,.14)
                    path=[p,p+FRONT*h*.61,p+direction*h*.59+FRONT*h*.38,p+direction*h+FRONT*h*.364]
                    curves.append((path,[.000112,.000083,.000047,.000012],0))
                if not upper:
                    self.strokes('Tear line '+hand,[(centers,[.000195]*len(centers),0)],[wet],'head',6)
                def lid(q):
                    influence=(1-smooth(.008,.017,abs(q.x-center.x))) if upper else 0
                    return {'head':1-influence,'blink_'+hand:influence}
                self.strokes(('Upper ' if upper else 'Lower ')+hand,curves,[lash],lid)
            print(self.name,hand,'visible aperture samples',len(boundaries[0]),flush=True)
        # Retain just the dense root of the original lid card between strands.
        for key,cutoff in (('eyelashes',.902),('eyebrows',.67 if self.name!='Nora' else .43)):
            m=self.parts[key].data.materials[0]
            next(n for n in m.node_tree.nodes if n.type=='MATH').inputs[1].default_value=cutoff


    def hair(self):
        # Remap groups of locks together, placing irregular, finer hairs across
        # the part and the temples. Use the artist's existing curve paths as guides.
        r = self.r
        z = self.centers['l'].z
        for key in ('parting','sweep','hairdress','hair-fibers','shaped-alpha-hair-cards'):
            obj=self.parts[key]
            for v in obj.data.vertices:
                p=v.co
                h=p.z-z
                if key=='hairdress' and h<.018:
                    continue
                f=smooth(.011,.047,h)*smooth(-.052,-.103,p.y)
                if self.name=='Nora' and key=='hairdress':
                    # Keep the satin ribbon taut over the coils. Its outline is
                    # independent of the multi-frequency displacement in the hair.
                    p.x*=1.04
                    p.y+=(p.y-self.centers['l'].y-.084)*.038
                    p.z+=.0027*sin(35*p.x-3*p.y)
                    continue
                wave=sin(56*p.x+32*p.y+45*h)+.46*sin(177*p.x-46*h+107*p.y)
                p.y+=f*(.0096+.0023*wave)
                p.z+=f*(.0039*wave+.0021*sin(111*p.x+56*h))
                p.x+=f*.0036*sin(82*h+78*p.y)
                if self.name=='Nora' and .021<h<.092:
                    p.y+=.007*f
                    p.x*=.982
            obj.data.update()
        sweep=self.parts['sweep']
        mats=list(sweep.data.materials)
        for i,m in enumerate(mats):
            m['antFabricSheen']=.158
            bsdf=m.node_tree.nodes.get('Principled BSDF')
            bsdf.inputs['Roughness'].default_value=.472+i*.047
            bsdf.inputs['Specular IOR Level'].default_value=.231
        curves=[]
        if self.name!='Nora':
            for k in range(320):
                start=k*29*5
                guide=[sum((sweep.data.vertices[start+i*5+j].co for j in range(5)),Vector())/5 for i in range(29)]
                for j in range(5):
                    n=r.randint(17,27)
                    radius=r.uniform(.000072,.000225)
                    phase=r.random()*tau
                    shift=Vector((r.uniform(-.002,.002),-r.uniform(.0004,.0049),r.uniform(-.004,.0025)))
                    fly=r.random()<.117
                    path=[]
                    for i in range(n):
                        t=i/(n-1)
                        offset=shift*(.63+.68*sin(pi*t))
                        offset+=Vector((cos(12*t+phase),-sin(9*t+phase),sin(7*t+phase)))*(.0033 if fly else .00093)
                        offset.z-=.0091*(1-t)**4*r.random()
                        path.append(guide[i]+offset)
                    curves.append((path,[radius*(1-.89*(i/(n-1))**3) for i in range(n)],r.choice((0,0,1,1,2))))
        else:
            # Soft ringlets around the band and temple, with a loose, coiled fringe.
            for sign in (-1,1):
                for k in range(88):
                    a=r.uniform(.18,1.32)
                    origin=Vector((sign*.083*sin(a),self.centers['l'].y+.084-.105*cos(a),z+.062+.01*sin(a)))
                    origin.y+=.007
                    d=Vector((sign*.010*cos(a),-.006,.039 if k%4 else -.026))
                    if k%4==0 and a<.47:
                        d.z=-.014
                    phase=tau*r.random()
                    for j in range(3):
                        radius=r.uniform(.002,.0044)
                        path=[]
                        for i in range(20):
                            t=i/19
                            v=phase+t*12.27+.35*j
                            path.append(origin+d*t+Vector((cos(v),sin(v),.499*cos(v)))*radius)
                        curves.append((path,[r.uniform(.00015,.00039)]*19+[.00005],j%2))
        self.strokes('Temple flyaways',curves,mats,'head',3)
        # Eyebrows are silhouette fibres over a softened underlayer.
        face=Surface(self.skin)
        brows=[]
        for sign in (-1,1):
            c=self.centers['l' if sign==1 else 'r']
            contour=[v.co for v in self.parts['eyebrows'].data.vertices if sign*v.co.x>0]
            for i in range(155):
                t=i/155
                x=sign*(.012+t*.041)
                near=sorted(contour,key=lambda v:abs(x-v.x))[:8]
                base=sum(p.z for p in near)/len(near)+r.uniform(-.0014,.0003)
                length=r.uniform(.0023,.0051)
                path=[]
                for j in range(5):
                    u=j*.25
                    try:
                        path.append(face.front(x+sign*length*u,base+.0028*sin(u*2.11)-.0042*u*t,.00074))
                    except ValueError:
                        break
                if len(path)==5:
                    brows.append((path,[.000092,.000141,.00013,.000091,.000027],r.choice([0,0,1])))
        self.strokes('Brow grain',brows,mats,'head',3)

    def fabric(self):
        coat=self.parts[{'Nora':'fitted-coffeehouse-shirt','June':'cropped-olive-field-jacket',
                         'Tess':'paneled-theater-dress-bodice'}[self.name]]
        neck=self.rig.data.bones['neck_01'].head_local.z
        # Tension folds converge toward the side seams, elbow and fastening line.
        # The same field applies to stitches and trim so they stay on the garment.
        for key,obj in self.parts.items():
            if obj!=coat and key not in ('tailoring','shirt-pocket','shirt-badge','shirt-cuff-l','shirt-cuff-r'):
                continue
            if obj==coat:
                refine_quads(coat)
            for v in obj.data.vertices:
                p=v.co
                x=abs(p.x)
                h=neck-p.z
                if key=='tailoring':
                    p.y+=.0042*smooth(.16,.085,h)*smooth(.13,.073,x)
                t=h+.032*sin(17*p.x)+.013*cos(66*p.x+4*h)+.06*x
                stretch=smooth(.083,.164,h)*smooth(.533,.416,h)
                gather=smooth(.028,.117,x)*stretch
                elbow=exp(-((x-.351)/.065)**2)
                w=.0037*sin(108*t)+.00186*sin(205*t+.77)+.0013*cos(354*t+15*x)
                p.y+=w*(gather+.71*elbow)*(-1 if p.y<-.011 else 1)
                p.z+=elbow*.0034*sin(148*x+23*p.y)
            obj.data.update()
        for m in self.parts['tailoring'].data.materials:
            if m.name.startswith('Pearl enamel') and self.name=='Nora':
                shader=m.node_tree.nodes.get('Principled BSDF')
                shader.inputs['Base Color'].default_value=(.48,.51,.37,1)
                shader.inputs['Roughness'].default_value=.655
                shader.inputs['Metallic'].default_value=0
            if m.name.startswith('Neckerchief'):
                shader=m.node_tree.nodes.get('Principled BSDF')
                shader.inputs['Roughness'].default_value=.665
                shader.inputs['Metallic'].default_value=0
                m['antFabricSheen']=.223
        # Uneven sebum around the nose/lips with dry outer cheeks. Gate the
        # variation in bind space and rasterise through the real face UVs.
        face=self.skin.data.materials[0]
        face['antDiffuseWrap']=.343
        tint=next(n for n in face.node_tree.nodes if n.type=='MIX')
        tint.inputs[7].default_value=(*{'Nora':(.98,.949,.92),'June':(.627,.506,.429),
                                        'Tess':(.998,.918,.846)}[self.name],1)
        shader=face.node_tree.nodes.get('Principled BSDF')
        shader.inputs['Specular IOR Level'].default_value=.263
        size=1024
        noise=np.random.default_rng(self.seed).normal(0,1,(size,size)).astype(np.float32)
        rough=.608+.041*average3(noise,1)+.014*noise
        mesh=self.skin.data
        uv=mesh.uv_layers.active.data
        mesh.calc_loop_triangles()
        center=self.centers['l']
        for tri in mesh.loop_triangles:
            p=mesh.vertices[tri.vertices[0]].co
            if abs(p.x)>.086 or p.y>center.y+.043 or abs(p.z-center.z)>.107:
                continue
            a,b,c=np.array([tuple(uv[i].uv) for i in tri.loops])*size
            x0,y0=np.maximum(0,np.floor(np.minimum(a,np.minimum(b,c))).astype(int))
            x1,y1=np.minimum(size,np.ceil(np.maximum(a,np.maximum(b,c))).astype(int))
            if x1<=x0 or y1<=y0:
                continue
            dx,dy=b-a,c-a
            det=dx[0]*dy[1]-dx[1]*dy[0]
            if abs(det)<1.e-7:
                continue
            v,u=np.ogrid[y0:y1,x0:x1]
            left,top=u+.5-a[0],v+.5-a[1]
            s,t=(left*dy[1]-top*dy[0])/det,(top*dx[0]-left*dx[1])/det
            inside=(s>=0)&(t>=0)&(s+t<=1)
            if not inside.any():
                continue
            verts=np.array([tuple(mesh.vertices[i].co) for i in tri.vertices])
            points=verts[0]+(verts[1]-verts[0])*s[inside,None]+(verts[2]-verts[0])*t[inside,None]
            x,h=np.abs(points[:,0]),points[:,2]-center.z
            oily=.117*np.exp(-(x/.015)**2-((h+.019)/.029)**2)+.072*np.exp(-(x/.038)**2-((h-.021)/.019)**2)
            lips=.174*np.exp(-(x/.021)**4-((h+.062)/.007)**2)
            rough[y0:y1,x0:x1][inside]-=oily+lips
        # Packed file-backed images can discard a pending resize on colour-space
        # change. Give the original identity to a fresh, correctly sized buffer.
        for tex in face.node_tree.nodes:
            if tex.type=='TEX_IMAGE' and tex.image and tex.image.get('antId') in (
                    self.stable+'.surface-skin-roughness', self.stable+'.surface-skin-normal'):
                del tex.image['antId']
        add_roughness(face,packed(self.work,self.name,'T zone','skin-roughness',roughness_rgb(np.clip(rough,.34,.74))))
        fine=average3(noise,1)
        surface=.076*fine-.064*np.maximum(-noise-1.4,0)**2+.094*average3(noise,4)
        vector=normal_encode(slopes(surface,.073,.124))
        add_normal(face,packed(self.work,self.name,'Complexion','skin-normal',vector),.46)


    def performance(self):
        # Keep gait, grips and foot placements authored in PeoplePose. The eyes
        # acquire the target before the head follows, then lead the return.
        anim=self.rig.animation_data
        old=anim.action
        p=self.rig.pose.bones
        for track in anim.nla_tracks:
            strip=track.strips[0]
            action=strip.action
            anim.action=action
            anim.action_slot=strip.action_slot
            length=round(strip.action_frame_end)
            record=[]
            for n in range(length+1):
                bpy.context.scene.frame_set(n)
                record.append(p['head'].rotation_quaternion.copy())
            for n,q in enumerate(record):
                t=n/length
                idle,walk=action.name=='Idle',action.name=='WalkInPlace'
                turn={'Nora':.119,'June':-.153,'Tess':.159}[self.name]
                attend=smooth(.114,.194,t)*(1-smooth(.60,.704,t))
                follow=smooth(.19,.392,t)*(1-smooth(.696,.938,t))
                smile=sin(pi*t)**2
                if walk:
                    yaw=.029*sin(2*tau*t)
                    pitch=-.042+.014*cos(2*tau*t)
                    headYaw=.019*sin(tau*t)
                    nod=.013*sin(2*tau*t)
                elif idle:
                    yaw=turn*(attend-.52*follow)+.008*sin(t*tau*3)
                    pitch=.029*attend-.009*sin(2*tau*t)
                    headYaw=turn*.43*follow
                    nod=.018*smile
                else:
                    # Serve: glance at the tray. Camera: acquire, then hold the
                    # viewfinder. Welcome: turn toward the approaching patron.
                    yaw={'Nora':-.062,'June':.042,'Tess':-.117}[self.name]*attend
                    pitch={'Nora':.19,'June':-.049,'Tess':-.034}[self.name]*attend
                    headYaw=turn*(.08 if self.name=='June' else .29)*follow
                    nod={'Nora':-.061,'June':-.018,'Tess':.036}[self.name]*follow
                head=p['head']
                head.rotation_quaternion=q @ Quaternion((0,1,0),headYaw) @ Quaternion((1,0,0),nod)
                head.keyframe_insert('rotation_quaternion',frame=n,group='head')
                for i,side in enumerate(('l','r')):
                    gaze=p['gaze_'+side]
                    gaze.rotation_quaternion=Quaternion((0,0,1),yaw+(-1 if i==0 else 1)*.019) @ Quaternion((1,0,0),pitch)
                    gaze.keyframe_insert('rotation_quaternion',frame=n,group=gaze.name)
            for layer in action.layers:
                for lane in layer.strips:
                    for bag in lane.channelbags:
                        for curve in bag.fcurves:
                            if 'head' in curve.data_path or 'gaze_' in curve.data_path:
                                for key in curve.keyframe_points:
                                    key.interpolation='LINEAR'
        anim.action=old
        bpy.context.scene.frame_set(0)


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--originals',required=True,type=Path)
    parser.add_argument('--work',required=True,type=Path)
    parser.add_argument('people',nargs='+',choices=('Nora','June','Tess'))
    args=parser.parse_args(sys.argv[sys.argv.index('--')+1:])
    dest=args.work.resolve()/'finishedV2'
    dest.mkdir(parents=True,exist_ok=True)
    folder=args.work.resolve()/'cache'/'cast'
    folder.mkdir(parents=True,exist_ok=True)
    for name in args.people:
        original=(args.originals/'People'/(name+'.blend')).resolve(strict=True)
        out=dest/original.name
        if out==original:
            raise ValueError('Refuse to replace original')
        bpy.ops.wm.open_mainfile(filepath=str(original),load_ui=False,use_scripts=False)
        bpy.context.preferences.filepaths.save_version=0
        bpy.context.preferences.filepaths.file_preview_type='NONE'
        before=digest(original)
        person=Portrait(name,folder)
        person.eyes()
        person.hair()
        person.fabric()
        from Grip import fit
        fit(person)
        person.performance()
        bpy.context.view_layer.update()
        if len(person.rig.data.bones)!=57 or len(person.rig.animation_data.nla_tracks)!=3:
            raise ValueError(name)
        summary={o['antId']:len(o.data.vertices) for o in person.export.all_objects if o.type=='MESH'}
        bpy.data.orphans_purge(do_recursive=True)
        bpy.ops.wm.save_as_mainfile(filepath=str(out),compress=True)
        if digest(original)!=before:
            raise RuntimeError('Input changed')
        write_json(out.with_suffix('.json'),dict(person=name,before=before,after=digest(out),meshes=summary))
        print('Portrait ready',name,len(summary),sum(summary.values()),flush=True)


if __name__=='__main__':
    main()
