"""Rebuild the public right-of-way, preserving the existing scene identities and foot positions."""
from pathlib import Path
import sys, random
from math import sin, cos, pi, tau, exp

import bpy
import numpy as np
from mathutils import Vector
here=Path(__file__).resolve().parent
sys.path[:0]=list(map(str,(here,here.parent,here.parents[1],here.parent/'StreetStudy',here.parent/'Districts',here.parent/'Foxtail')))
from PrepareArt import write_json,digest
from DistrictGeometry import bark_limb,alder_spray
from Buildings import extend
from Fabrication import Finishes, Draw, samples
from Surface import packed, norm
from TownMaterials import png, tile_noise

UP=Vector((0,0,1))
def radial(a):return Vector((cos(a),sin(a),0))


def point(root,radius,a,z):
    return root+Vector((cos(a)*radius,sin(a)*radius,z))


def new_tree(objects,i,x,y,z,radius,height,salt):
    stem=objects[f'district.street.alder.{i:02}.trunk']
    old=objects[f'district.street.alder.{i:02}.leaves']
    bark,peel=stem.data.materials[:2]
    foliage=old.data.materials[0]
    foliage['antDiffuseWrap']=.415
    leaf=list(old.data.materials)[1:]
    assert len(leaf)>=3
    wood=Draw('Black alder heartwood',f'core.{i}',1.74)
    p=Draw('Alternate alder branchlets',f'crown.{i}',.7)
    rng=random.Random(salt)
    U=rng.uniform
    # Streetward phototropism, split leaders and canopy clearance over the lane.
    outside=1 if y<-6 else -1
    root=Vector((x,y,z))
    d=Vector((U(-.185,.173),outside*.28,0))
    pts=[root+UP*h+d*q+Vector((sin(h*2.65)*.047,cos(1.28*h)*.027,0))for h,q in
        ((-.09,0),(.085,0),(.19,0),(.53,.096),(1.11,.17),(1.75,.155),(2.33,.391),(2.769,.564),(3.168,.794),(3.65,1))]
    bark_limb(wood,pts,[radius*r for r in (1.82,1.74,1.51,1.19,1.025,.992,.951,.73,.59,.395)],bark,18)
    for j in range(9):
        a=j*2.39996
        bark_limb(wood,[root+UP*.54,point(root,.136,a,.178),point(root,.285,a,.097),point(root,.396,a,.059)],
                  [.079,.081,.036,.009],bark,8)
    for j in range(6):
        origin=pts[4+j%4]
        a=j*2.39996
        base=origin+radial(a)*radius*.71
        bud=base+radial(a)*U(.093,.194)+UP*U(.053,.168)
        bark_limb(wood,[base,base.lerp(bud,.58),bud],[.081,.059,.041],bark,10)
        wood.roll(bud,(bud-base).normalized(),[(-.005,.038),(.004,.037)],peel,10,True)
    # Protect the diner canopy, projecting signs and the commercial facade.
    def clear(pt):
        d=(pt.y-y)*outside
        if d<-.59:pt.y=y+outside*(-.59-.21*(1-exp(2*(d+.59))))
        pt.z=max(3.042 if d<1.02 else 3.697,pt.z)
        if i==2 and pt.x>10.68:
            # Prune the shop-side scaffold above the projecting restaurant sign.
            clearance=min(1.,max(0.,(pt.x-10.68)*2.13))
            pt.z+=max(0.,4.68-pt.z)*clearance
        return pt
    for leader in range(9):
        a=leader*2.399963+salt*.073
        main=radial(a)
        main.y=outside*(main.y+.185)
        side=UP.cross(main)
        start=pts[6+min(3,leader//2)]
        t=(leader+.42)/9.0
        span=(.855-.37*t)*U(2.46,3.7)
        h=height*(.515+.467*t)+U(-.228,.279)
        top=clear(root+main*span+UP*h+d*.86)
        bow=clear(start.lerp(top,.45)+side*U(-.34,.33)+UP*U(.0,.46))
        joint=clear(bow.lerp(top,.547)+UP*U(-.17,.224)+side*U(-.23,.17))
        bark_limb(wood,[start,bow,joint,top],[radius*.621,.072,.048,.026],bark,10)
        for branch in range(8):
            foot=bow.lerp(joint,branch*.27)if branch<4 else joint.lerp(top,(branch-3)*.25)
            b=main*U(.283,.934)+side*((-1)**branch)*U(.403,1.253)
            shoot=clear(foot+b+UP*U(-.366,1.057))
            elbow=clear(foot.lerp(shoot,.57)-UP*.08+side*U(-.16,.14))
            bark_limb(wood,[foot,elbow,shoot],[.033,.017,.005],peel,6)
            for sprig in range(5):
                start=elbow.lerp(shoot,.25*sprig)
                a=rng.random()*tau
                dr=radial(a)
                end=clear(start+dr*U(.365,.82)+UP*U(-.35,.61))
                mid=clear(start.lerp(end,.45)-UP*.095)
                bark_limb(wood,[start,mid,end],[.011,.007,.0018],peel,5)
                for j in range(6):
                    axis=radial(a+j*2.4)
                    pos=mid.lerp(end,j/5)
                    direction=axis+UP*U(-.682,1.457)
                    length=U(.278,.475)
                    alder_spray(p,pos,direction,length,U(.704,.923),U(-1.239,1.27),U(-.18,.072),foliage)
                # The contour gets individual folded leaves. UV ordinate follows the petiole.
                for j in range(5):
                    orig=mid.lerp(end,(j+1)*.2)
                    a1=radial(a+2.4*j)
                    side1=UP.cross(a1)
                    m=leaf[rng.choice((0,1,0,1,2))]
                    span=U(.076,.137)
                    tip=orig+(a1+UP*U(-.564,.499))*span
                    spine=orig.lerp(tip,.512)+UP*span*.106
                    for sign in (1,-1):
                        crease=spine+side1*sign*span*.282-UP*span*.077
                        q=[orig,crease-a1*span*.236,crease,tip,spine]
                        p.panel(q[::sign],m,[(0,0),(.1,.323),(.05,.62),(.5,1),(.5,.524)][::sign])
    extend(stem,wood,replace=True)
    extend(old,p,replace=True)
    print('Alder',i,len(wood.faces),len(p.faces),flush=True)


def distant(obj,n):
    """Split the broad low-poly silhouette into offset, asymmetrical fans of branch tips."""
    import bmesh
    bm=bmesh.new()
    bm.from_mesh(obj.data)
    rim={}
    triangles=[t for t in bm.faces if len(t.verts)==3]
    for t in triangles:
        for v in t.verts:rim[v]=rim.get(v,0)+1
    rng=random.Random(2625+n)
    leaders=0
    for v,count in rim.items():
        if count<5:continue
        branches=[u for u in v.link_edges if u.other_vert(v).co.z<v.co.z]
        if len(branches)<4:continue
        # A single smooth cone silhouette reads as a solid green pyramid even at 60 m.
        # Fan out the lower edges, then interrupt the edge with alternating recesses.
        leaders+=1
        for edge in branches:
            tip=edge.other_vert(v)
            delta=tip.co-v.co
            tip.co.x+=delta.x*rng.uniform(-.156,.36)
            tip.co.y+=delta.y*rng.uniform(-.18,.35)
            tip.co.z+=delta.z*rng.uniform(-.13,.117)
    for t in triangles:
        if not t.is_valid:continue
        tip=max(t.verts,key=lambda v:v.co.z)
        if rim.get(tip,0)<5:continue
        ends=[v for v in t.verts if v!=tip]
        if min((v.co-tip.co).length for v in ends)<.31:continue
        mid=ends[0].co.lerp(ends[1].co,rng.uniform(.31,.59))
        edge=next(e for e in t.edges if tip not in e.verts)
        _,notch=bmesh.utils.edge_split(edge,ends[0],.43)
        notch.co=mid.lerp(tip.co,rng.uniform(.14,.47))
    bm.to_mesh(obj.data)
    bm.free()
    obj.data.update()
    return leaders


def road_paint(data,f,work):
    # Mineral chips expose dark stone through paint without polygon decals fighting the road.
    folder=work/'cache/markings'
    folder.mkdir(exist_ok=True,parents=True)
    for name,albedo in [('Traffic marking off-white',(.722,.711,.642)),('Traffic marking oxidized amber',(.899,.538,.088))]:
        mat=data.materials[name]
        n=1024
        rng=np.random.default_rng(521 if 'white' in name else 875)
        asphalt,nrm,orm=f.maps.source('asphalt_02',n)
        shade=tile_noise(n,7,6,rng)*.44+tile_noise(n,39,28,rng)*.43+tile_noise(n,169,232,rng)*.65
        scuff=np.clip((shade+.73*asphalt.mean(axis=2)-.659)*4,0,1)
        coarse=tile_noise(n,278,256,rng)
        base=albedo*(.891+.21*(asphalt.mean(axis=2)-.34)+.071*coarse+.083*shade)[...,None]
        base=base*(1-scuff[...,None])+asphalt*scuff[...,None]
        finish=orm.copy()
        finish[:,:,1]=np.clip(orm[:,:,1]*.83+.09*coarse+.078*scuff,.37,.96)
        pics=[]
        for key,image in (('color',base),('normal',norm(nrm,.71)),('orm',finish)):
            out=folder/('foundry-'+('white'if 'white'in name else 'yellow')+'-'+key+'.png')
            png(out,packed(image))
            pics.append(out)
        f.maps.apply(mat,'traffic',files=pics)


def build(work):
    src=work/'base/SourceArt/Districts/PublicRealm.blend'
    bpy.ops.wm.open_mainfile(filepath=str(src),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    models={o['antId']:o for o in bpy.data.collections['Export'].all_objects if o.type=='MESH'}
    for i,(x,y,z,r,h,salt)in enumerate(((-13.8,-1.62,.023,.192,8.73,321),(-8.93,-2.28,.025,.144,6.84,411),
        (10.78,-2.03,.025,.182,7.64,541),(20.45,-11.18,.023,.173,8.526,250),(-11.46,-11.08,.023,.142,6.88,619))):
        new_tree(models,i,x,y,z,r,h,salt)
    maps=work/'maps'if(work/'maps').is_dir()else work.parent/'silver/maps'
    finishes=Finishes(maps,work/'cache/public')
    finishes.source('asphalt_02')
    road_paint(bpy.data,finishes,work)
    changed=sum(distant(o,i)for i,(k,o)in enumerate(sorted(models.items())) if k.startswith('district.horizon.woodland.'))
    print('Distant whorls',changed,flush=True)
    assert changed>100
    target=work/'built/PublicRealm.blend'
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(target),compress=True)
    write_json(target.with_suffix('.json'),dict(before=digest(src),after=digest(target),trees=5,whorls=changed,maps=finishes.used))


if __name__=='__main__':build(Path(sys.argv[sys.argv.index('--')+1]))

