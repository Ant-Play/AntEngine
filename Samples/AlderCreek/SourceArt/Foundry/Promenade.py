"""Two supporting performances, derived from the town's editable rigs.
Only the walking and resting actions are needed on the promenade.
"""
import bpy
from math import sin,cos,pi,tau
import numpy as np
from pathlib import Path
import sys

here=Path(__file__).resolve().parent
sys.path[:0]=list(map(str,(here.parent,here.parent/'Districts',here.parents[1])))
from CoachSurface import Shell,samples,arc
from TownMaterials import Palette,png
from PrepareArt import write_json,digest


def tint(obj,cloth,folder,person):
    material=obj.data.materials[0]
    node=material.node_tree.nodes.get('Principled BSDF')
    # Preserve the original creases, stitched buttonholes and UV seams.
    color=node.inputs['Base Color']
    if not color.links:
        color.default_value=(*cloth,1)
        return
    image_node=color.links[0].from_node
    if image_node.type!='TEX_IMAGE':raise ValueError((person,image_node.type))
    source=image_node.image
    w,h=source.size
    buf=np.empty(w*h*4,dtype=np.float32)
    source.pixels.foreach_get(buf)
    v=buf.reshape(h,w,4)[:,:,:3]
    light=v.mean(axis=2)
    linear=np.array(cloth,dtype=np.float32)*(light/np.maximum(np.mean(light),.001))[...,None]
    col=np.where(linear<.0031308,12.92*linear,1.055*np.maximum(0,linear)**(1/2.4)-.055)
    f=folder/(person+'-woven.png')
    png(f,np.rint(np.clip(col,0,1)*255).astype('uint8'))
    im=bpy.data.images.load(str(f),check_existing=False)
    im['antId']='foundry.'+person.lower()+'.fabric'
    im.pack()
    im.filepath_raw='//Wardrobe/'+f.name
    image_node.image=im
    material.diffuse_color=(*cloth,1)
    material.name=person+' brushed cotton'


def lower_cost(o,ratio):
    if ratio>=1:return
    # Apply in binding space. The Armature modifier stays last and live.
    bpy.ops.object.select_all(action='DESELECT')
    o.select_set(True)
    bpy.context.view_layer.objects.active=o
    modifier=o.modifiers.new('Street distance','DECIMATE')
    modifier.ratio=ratio
    modifier.use_collapse_triangulate=True
    bpy.ops.object.modifier_move_to_index(modifier=modifier.name,index=0)
    bpy.ops.object.modifier_apply(modifier=modifier.name)
    assert len(o.data.polygons)>0
    o.select_set(False)


def outfit(work,person,original):
    path=here.parent/'People'/(original+'.blend')
    bpy.ops.wm.open_mainfile(filepath=str(path),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    c=bpy.data.collections['Export']
    c['antId']='alder-creek.people.'+person.lower()+'.resident'
    c['antName']=person
    rig,=(o for o in c.all_objects if o.type=='ARMATURE')
    members={o['antId'].split('.')[-1]:o for o in c.all_objects if o.type=='MESH'}
    folder=work/'cache/walkers'
    folder.mkdir(exist_ok=True,parents=True)
    hat=person=='Iris'
    jacket=members['paneled-theater-dress-bodice' if hat else 'cropped-olive-field-jacket']
    tint(jacket, (.032,.154,.173) if hat else (.438,.171,.044),folder,person)
    layer=members['skin'].data.uv_layers.active.name
    crown=max(v.co.z for v in members['skin'].data.vertices)
    for label,ob in members.items():
        if label in ('temple-flyaways','brow-grain','contour-locks','hair-fibers','edge-curls','hairdress',
                     'lower-wet-margin-r','lower-wet-margin-l','lid-crest-l','lid-crest-r','parting',
                     'upper-lid-crease-r','upper-lid-crease-l','job-prop','rangefinder','tailoring','jewel','shirt-badge'):
            bpy.data.objects.remove(ob,do_unlink=True)
            continue
        if label=='sweep':
            lower_cost(ob,.162 if hat else .098)
        elif label=='skin':
            for v in ob.data.vertices:
                z=v.co.z
                if z>crown-.178:
                    chin=max(0.,1.-abs(z-(crown-.167))/.072)
                    v.co.x*=1.+(.046 if hat else -.043)*chin
            lower_cost(ob,.404)
        elif label=='eyeballs':lower_cost(ob,.175)
        elif ob==jacket:lower_cost(ob,.347)
        elif len(ob.data.vertices)>6400:lower_cost(ob,.45)
        ob['antId']='foundry.walk.'+person.lower()+'.'+label

    pal=Palette(folder)
    def attach(mesh,bone):
        o=mesh.finish(c)
        o.data.uv_layers.active.name=layer
        weights=o.vertex_groups.new(name=bone)
        weights.add(list(range(len(o.data.vertices))),1.,'REPLACE')
        o.modifiers.new('Street binding','ARMATURE').object=rig
        return o
    if hat:
        straw=pal.plain('Hemp sunhat',(.481,.315,.141),.755,double=True)
        band=pal.plain('Velvet trim',(.031,.061,.051),.63)
        p=Shell('Iris broad brim hat','foundry.iris.hat',.082)
        p.sheet(arc(76),samples(.075,.215,7),lambda a,r:(r*cos(a),-.022+r*sin(a)*.852,
            crown-.061-.121*(r-.13)+.011*sin(a*2+.6)*r/.215),(0,0,1),straw)
        p.turned((0,-.022,crown-.064),[(.121,0),(.115,.069),(.109,.113),(.092,.12),(.022,.113)],straw,54)
        p.turned((0,-.022,crown-.059),[(.122,0),(.12,.031)],band,48)
        p.oval((.104,-.057,crown-.043),(.029,.055,.023),band,7,16)
        attach(p,'head')
    else:
        # A wool watch cap with a separately rolled brim.
        knit=pal.plain('Mulberry cap',(.105,.031,.051),.877)
        rib=pal.plain('Darned hem',(.191,.057,.036),.82)
        p=Shell('Jean knitted cap','foundry.jean.cap',.151)
        p.oval((0,.008,crown-.023),(.114,.135,.098),knit,20,42)
        for i in range(4):
            p.tube([(.113*cos(t),.007+.134*sin(t),crown-.067+.007*i-.003*sin(t))for t in arc(46)],
                   .006,rib,7)
        attach(p,'head')
        # Refit the two-handed pose to a parcel at the actual lower hand.
        # Map the posed paper sack into binding space before skinning.
        from mathutils import Vector
        rig.animation_data_create()
        rig.animation_data.use_nla=False
        rig.animation_data.action=bpy.data.actions['Idle']
        bpy.context.scene.frame_set(16)
        anchor=rig.pose.bones['hand_l']
        to_bind=rig.matrix_world @ rig.data.bones['hand_l'].matrix_local @ anchor.matrix.inverted() @ rig.matrix_world.inverted()
        paper=pal.plain("Kraft paper",(.517,.283,.102),.786,double=True)
        fold=pal.plain("Bag folds",(.295,.158,.043),.91)
        bread=pal.plain("Bakehouse loaf",(.741,.338,.075),.756)
        p=Shell("Market bag with bread","foundry.jean.parcel",.24)
        def rim(z,w,d):
            return [(-.004+x*w,-.371+y*d,z)for x,y in [(-1,-1),(1,-1),(1,1),(-1,1)]]
        a=rim(1.07,.103,.056)
        p.panel(a[::-1],fold)
        for z,w,d in [(1.088,.108,.062),(1.19,.117,.071),(1.281,.123,.064),(1.295,.12,.063)]:
            b=rim(z,w,d)
            for i in range(4):
                p.panel([a[i-1],a[i],b[i],b[i-1]],paper if i%2 else fold)
            a=b
        for x in (-.046,.017):
            p.oval((x,-.368,1.262),(.032,.045,.137 if x<0 else .102),bread,10,16)
        p.tube([(-.067,-.437,1.291),(-.03,-.44,1.339),(.03,-.44,1.34),(.065,-.437,1.291)],.004,paper,8)
        p.vertices=[tuple(to_bind@Vector(v))for v in p.vertices]
        attach(p,'hand_l')
        rig.animation_data.action=None
    for action in list(bpy.data.actions):
        if action.name not in ('Idle','WalkInPlace'):
            bpy.data.actions.remove(action,do_unlink=True)
        else:action.use_fake_user=True
    rig.name=person+' rig'
    bpy.context.view_layer.update()
    vertices=sum(len(o.data.vertices)for o in c.all_objects if o.type=='MESH')
    bpy.data.orphans_purge(do_recursive=True)
    target=work/'built'/(person+'.blend')
    bpy.ops.wm.save_as_mainfile(filepath=str(target),compress=True)
    write_json(target.with_suffix('.json'),dict(original=digest(path),blend=digest(target),vertices=vertices,
        crown=crown,clips=[a.name for a in bpy.data.actions]))
    print(person,crown,vertices,flush=True)


if __name__=='__main__':
    work=Path(sys.argv[sys.argv.index('--')+1])
    outfit(work,'Jean','June')
    outfit(work,'Iris','Tess')

