"""Geometry-led grass and ground litter, with restrained masked edges and rooted wind."""
from math import sin,cos,pi,tau
from mathutils import Vector
import bpy,random
import numpy as np
from TownMaterials import png
from Habitat import ROOTS,NEW_TREES,Survey
from PrepareArt import write_json
from Buildings import extend
from CoachSurface import Shell,samples

UP=Vector((0,0,1))


def blade_material(pal,kind,base):
    mat=pal.plain('Hollow blades '+kind,(1,1,1),.791,double=True)
    mat['antDiffuseWrap']=.401
    h,w=256,64
    s,t=np.meshgrid(np.linspace(-1,1,w),np.linspace(0,1,h))
    vein=.683+.242*t+.075*cos(.71)+.115*np.cos(13*s+.214*t)
    vein+=.16*np.exp(-(s/.156)**2)
    scale=vein*(.63+.47*t)
    tint=np.asarray(base)*scale[:,:,None]+t[:,:,None]**4*[.069,.027,.014]
    alpha=np.clip((.966-np.abs(s)-.106*t+.032*np.sin(t*36))*9.7,0,1)
    rgba=np.concatenate([tint,alpha[:,:,None]],axis=2)
    path=pal.cache/('bunchgrass-'+kind+'.png')
    png(path,np.rint(np.clip(rgba,0,1)*255).astype('u1'))
    image=bpy.data.images.load(str(path),check_existing=True)
    image['antId']='alder.juniper.bunchgrass.'+kind
    image.pack();image.filepath_raw='//textures/'+path.name
    tree=mat.node_tree;bs=tree.nodes['Principled BSDF']
    tex=tree.nodes.new('ShaderNodeTexImage');tex.image=image
    cut=tree.nodes.new('ShaderNodeMath');cut.operation='GREATER_THAN';cut.inputs[1].default_value=.33
    tree.links.new(tex.outputs['Alpha'],cut.inputs[0]);tree.links.new(cut.outputs[0],bs.inputs['Alpha'])
    tree.links.new(tex.outputs['Color'],bs.inputs['Base Color'])
    return mat


def sprig(p,start,height,heading,m,wet,rng,n):
    for j in range(n):
        a=heading+2.39996*j+rng.uniform(-.414,.414)
        h=height*rng.uniform(.516,1.229)
        d=Vector((cos(a),sin(a),0))
        toward=(.59*d+.41*Vector((cos(heading),sin(heading),0))).normalized()
        s=Vector((-d.y,d.x,0))
        bend=rng.uniform(.239,.957)
        width=rng.uniform(.0031,.0086)*(1+wet*.439)
        origin=start+d*h*.098
        last=None
        for f in (0,.331,.74,1.):
            center=origin+UP*h*(1.29*f-.47*f*f)+toward*h*(.069*f+.8*bend*f*f)+s*(f*h*.037)
            w=width*(1.008-f**2.2)
            left=center-s*w;right=center+s*w
            if last is not None:
                p.panel([last[0],last[1],right,left],m,[(0,last[2]),(1,last[2]),(1,f),(0,f)])
            last=(left,right,f)


def bracken(p,root,azimuth,height,green,rng):
    for j in range(5):
        a=azimuth+2.39996*j
        d=Vector((cos(a),sin(a),0));s=d.cross(UP)
        h=height*rng.uniform(.52,1.16)
        def center(t):return root+(t*t*.914*h)*d+UP*h*(1.763*t-1.124*t*t)
        p.hose([center(k/8)for k in range(9)],.0039,green,4)
        for i in range(1,9):
            t=i/9
            stem=center(t)
            for side in (-1,1):
                dist=h*.234*sin(t*pi)**.661
                tip=stem+(s*side+d*.66)*dist+UP*dist*rng.uniform(.114,.46)
                c=stem.lerp(tip,.486)
                p.panel([stem,c+d*dist*.29,tip,c-d*dist*.23],green)


def populate(survey,wood,foliage,pal,nearest):
    greens=[blade_material(pal,n,c)for n,c in [('dry',(.673,.551,.244)),('spring',(.473,.523,.211)),
        ('brook',(.342,.438,.179))]]
    moss=pal.plain('Waterside fronds',(.115,.21,.043),.843,double=True)
    shale=pal.plain('Iron shale',(.162,.114,.087),.816)
    rng=random.Random(57368)
    r=np.random.default_rng(3519)
    # Candidate cell jitter prevents regular rows. A correlated survival
    # function leaves bare earth in rock channels and short cuts beside paths.
    xx,yy=np.meshgrid(np.arange(-14.76,17.78,.287),np.arange(.25,42.86,.287))
    x=xx.ravel()+r.uniform(-.134,.134,xx.size)
    y=yy.ravel()+r.uniform(-.134,.134,yy.size)
    z,slope,moist,clear,mown=survey.cover(x,y)
    edge=np.full(x.shape,10.)
    for u,v,w,*_ in ROOTS+NEW_TREES:edge=np.minimum(edge,np.hypot(x-u,y-v)-w*.0604)
    wave=.092*np.sin(x*1.512-y*.616)+.083*np.sin(y*1.61+x*.12)+.117*np.sin(1.646*x+.71*y)
    survival=.327+.239*moist+.11*mown-.748*slope+wave
    draw=r.random(x.size)
    ids=np.where((clear>.246)&(edge>.214)&(draw<survival)&(z>-.419)&(slope<.421))[0]
    report=dict(candidates=len(x),sites=len(ids),clearance=float(np.min(clear[ids])),types=[0,0,0],
        grassBlades=0,ferns=0,shale=0,short=[],tall=[],anchors=[])
    for k in ids:
        u,v,h=float(x[k]),float(y[k]),float(z[k])
        center=Vector((u,v,h-.022))
        reach=(.112+.368*float(moist[k])+.037*math_wave(u,v))*(1-.641*mown[k])
        reach=float(min(reach*rng.uniform(.672,1.163),float(clear[k])*.782,.491))
        direction=.31+.424*sin(.446*v+.269*u)+rng.uniform(-.52,.52)
        site=nearest(u,v);wet=float(moist[k])
        group=max(0,min(2,int(wet*2.92+rng.uniform(-.26,.26))))
        report['types'][group]+=1
        blades=rng.randint(7,14)
        sprig(foliage[site],center,reach,direction,greens[group],wet,rng,blades)
        report['grassBlades']+=blades
        if mown[k]>.84:report['short'].append(reach)
        if mown[k]<.15:report['tall'].append(reach)
        if wet>.613 and reach>.244 and rng.random()<.266:
            bracken(wood[site],center,direction,reach,moss,rng)
            report['ferns']+=1
        if k%13==0:report['anchors'].append([u,v,h,reach,wet,float(mown[k]),site])
    for k in np.where((slope>.125)&(slope<.631)&(clear>.316)&(z>-.419)&(draw<.21))[0]:
        site=nearest(x[k],y[k]);r=rng.uniform(.056,.15)
        wood[site].oval((x[k],y[k],z[k]-.016),(r,.67*r,.517*r),shale,5,9)
        report['shale']+=1
    for key in ('short','tall'):report[key]=float(np.mean(report[key]))
    print('UNDERSTOREY',len(ids),report['grassBlades'],report['ferns'],report['short'],report['tall'],flush=True)
    return report


def math_wave(x,y):return sin(x*3.42-y*.912)

