"""Reusable plants for the Alder Creek gardening tools. Metres, Z up, root at local zero."""
from math import sin, cos, tau, pi
from pathlib import Path
import random
import sys
import bpy
from mathutils import Vector
import numpy as np

ART=Path(__file__).resolve().parent.parent
sys.path[:0]=[str(ART),str(ART/'Districts'),str(ART.parent)]
from TownGeometry import Part
from TownMaterials import Palette, png
from DistrictGeometry import bark_limb, alder_spray
from Orchard import needles
from StreetSurfaces import material
from PublicRealm import leaf_spray_material

Z=Vector((0,0,1))


def radial(theta):
    return Vector((cos(theta),sin(theta),0))


def petal(palette,name,color,tint,seed):
    size=512
    y,x=np.mgrid[:size,:size].astype(float)/size
    # A tapered petal silhouette with longitudinal veins and a coloured throat.
    y=1-y
    u=x-.5+.035*np.sin(y*pi)
    half=.46*np.sin(pi*np.clip(y,0,1))**.63*(.35+y)
    edge=np.clip((half-np.abs(u))*size+.35,0,1)
    fuzz=np.random.default_rng(seed).normal(0,.027,(size,size))
    vein=.104*np.cos(36*u/(y+.3)+.53*np.sin(11*y))
    shade=np.clip(.92+vein+.08*y+fuzz,.44,1.23)
    fade=np.clip((y-.08)/.41,0,1)[...,None]
    rgb=(np.array(tint)*(1-fade)+np.array(color)*fade)*shade[...,None]
    rgba=np.dstack((rgb,edge))
    filename=palette.cache/(name+'.png')
    png(filename,np.rint(np.clip(rgba,0,1)*255).astype(np.uint8))
    mat=palette.plain('Nursery '+name,(1,1,1),.72,double=True)
    mat['antDiffuseWrap']=.4
    image=bpy.data.images.load(str(filename))
    image['antId']='nursery.map.'+name
    image.pack()
    tree=mat.node_tree
    tex=tree.nodes.new('ShaderNodeTexImage')
    tex.image=image
    cutoff=tree.nodes.new('ShaderNodeMath')
    cutoff.operation='GREATER_THAN'
    cutoff.inputs[1].default_value=.43
    bsdf=tree.nodes.get('Principled BSDF')
    tree.links.new(tex.outputs['Alpha'],cutoff.inputs[0])
    tree.links.new(cutoff.outputs[0],bsdf.inputs['Alpha'])
    tree.links.new(tex.outputs['Color'],bsdf.inputs['Base Color'])
    return mat


def blossom(part,at,phase,scale,mat,gold):
    for j in range(6):
        arm=radial(phase+j*tau/6)
        alder_spray(part,at,arm+Z*(.22+.28*sin(j*12.7)),.043*scale,.83,j*.11-.26,.118,mat)
    part.turned(tuple(at),[(.011*scale,-.002),(.013*scale,.005),(.008*scale,.013)],gold,8)


def grow(name,index,flower,stem,bark,leaf,gold):
    rng=random.Random(17741+index)
    base,mid,near=[Part(name+' '+n,'nursery.'+name+'.'+n,.46) for n in ('silhouette','middle','near')]
    if name in ('willow','pine'):
        pine=name=='pine'
        height=4.88 if pine else 3.83
        count=16 if pine else 11
        spine=[Vector((.063*sin(i*.79),.065*sin(i*.54),height*i/12-.056)) for i in range(13)]
        bark_limb(base,spine,[.121*(1-i/13)**1.14+.012 for i in range(13)],bark,20)
        # Raised root collars merge into the twisted trunk, breaking the cylindrical foot.
        wood=random.Random(733+index)
        for i in range(9):
            angle=tau*i/9
            high=wood.uniform(.25,.55)
            path=[spine[1]+Z*high*.5+radial(angle)*.068,
                  radial(angle+.09)*.128+Z*high*.53,
                  radial(angle+.18)*.213+Z*.068,radial(angle+.1)*wood.uniform(.4,.56)-Z*.075]
            bark_limb(base,path,[.028,.052,.048,.011],bark,9)
        for arm in range(count):
            theta=arm*2.39996+rng.uniform(-.23,.23)
            f=arm/count
            foot=spine[3+int(8*f)]
            axis=radial(theta)
            side=axis.cross(Z)
            length=(1.24-.98*f if pine else 1.06-.35*f)*rng.uniform(.8,1.16)
            end=foot+axis*length+Z*(.13 if pine else .64)
            knuckle=foot.lerp(end,.46)+side*rng.uniform(-.17,.17)+Z*.082
            bark_limb(base,[foot,knuckle,end],[.047*(1-f)+.013,.023,.006],bark,7)
            for i in range(7):
                t=(i+1)/7
                join=knuckle.lerp(end,t)
                direction=(axis*.56+side*(-1)**i*.88+Z*rng.uniform(-.32,.51)).normalized()
                tip=join+direction*length*.36
                bark_limb(base,[join,tip],[.011,.0026],bark,5)
                for j in range(9):
                    d=(direction+.6*radial(j*2.4)+Z*rng.uniform(-.42,.43)).normalized()
                    if not pine:
                        d=(d-Z*(.13+.46*(i/6))).normalized()
                    scale=(.54 if pine else .445)*rng.uniform(.62,1.19)
                    root=join.lerp(tip,rng.uniform(.38,1.0))
                    part=base if j<5 else mid if j<8 else near
                    alder_spray(part,root,d,scale*(1 if j<8 else .47),
                                .89 if pine else .63,rng.uniform(-1.1,1.3),-.068 if pine else -.14,leaf)
        for i in range(15):
            alder_spray(base,spine[11],Z+radial(i*2.4)*rng.uniform(.44,1.12),.58,.82,i*.57,.048,leaf)
        for i in range(6):
            arm=radial(tau*i/6)
            bark_limb(base,[spine[0]+Z*.32,arm*.15+Z*.074,arm*.43-Z*.046],[.057,.067,.018],bark,9)
    else:
        bush=name=='currant'
        for i in range(19 if bush else 10):
            theta=i*2.4
            spread=radial(theta)
            h=rng.uniform(.42,.73) if bush else rng.uniform(.15,.33)
            width=rng.uniform(.21,.39) if bush else rng.uniform(.04,.15)
            tip=spread*width+Z*h
            branch=Vector((0,0,-.036 if bush else -.017))
            knee=tip*.48+radial(theta+.74)*.039
            bark_limb(base,[branch,knee,tip],[.012,.007,.003] if bush else [.004,.002,.0012],stem,5)
            for j in range(9 if bush else 5):
                t=rng.uniform(.1,.95)
                at=branch.lerp(knee,t*2) if t<.5 else knee.lerp(tip,t*2-1)
                d=radial(theta+j*2.4)+Z*rng.uniform(.28,.71)
                alder_spray(base if j<3 else mid,at,d,rng.uniform(.163,.27) if bush else rng.uniform(.052,.131),
                            .75,j*.51-.73,-.082,leaf)
            if not bush or i%2==0:
                blossom(base if i%3==0 else mid,tip,theta,1.24 if bush else .98,flower,gold)
                offset=spread*.028+Z*.018
                bark_limb(near,[tip-.05*Z,tip+offset],[.002,.001],stem,5)
                blossom(near,tip+offset,theta+.61,.7,flower,gold)
    return base,mid,near


def build(target,cache):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    bpy.context.scene.unit_settings.system='METRIC'
    export=bpy.data.collections.new('Export')
    bpy.context.scene.collection.children.link(export)
    pal=Palette(cache)
    leaves=leaf_spray_material(pal)
    pine=needles(pal)
    for i,m in enumerate((leaves,pine)):
        m['antDiffuseWrap']=.41
        m['antId']='nursery.spray.'+str(i)
        for node in m.node_tree.nodes:
            if node.type=='TEX_IMAGE':
                node.image['antId']='nursery.spray.image.'+str(i)
                node.image['antVirtualTexture']=True
    blossom1=petal(pal,'buttercup',(.99,.71,.22),(.77,.266,.047),71)
    blossom2=petal(pal,'lilac',(.82,.634,.98),(.408,.134,.57),80)
    stem=pal.plain('Nursery stem',(.044,.118,.022),.77)
    bark=material(pal,'Nursery bark','bark',.93,1721,size=1024,virtual=True)
    for node in bark.node_tree.nodes:
        if node.type=='TEX_IMAGE':
            node.image['antId']='nursery.bark.'+node.image.name
    gold=pal.plain('Nursery pollen',(.711,.273,.02),.64)
    for i,name in enumerate(('willow','pine','currant','poppy','phlox')):
        collection=bpy.data.collections.new(name.capitalize())
        export.children.link(collection)
        collection.asset_mark()
        for layer in grow(name,i,blossom2 if name in ('phlox','currant') else blossom1,
                          stem,bark,pine if name=='pine' else leaves,gold):
            obj=layer.finish(collection)
            obj['plantSpecies']=name
            obj['plantDetail']=layer.key.split('.')[-1]
    bpy.data.orphans_purge(do_recursive=True)
    if target.exists():raise FileExistsError(target)
    bpy.ops.wm.save_as_mainfile(filepath=str(target),compress=True)
    print({o['antId']:len(o.data.polygons) for o in export.all_objects})


if __name__=='__main__':
    build(*(Path(arg) for arg in sys.argv[sys.argv.index('--')+1:]))
