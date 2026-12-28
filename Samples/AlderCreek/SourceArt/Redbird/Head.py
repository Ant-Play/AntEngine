"""Facial topology, wet eye surfaces and an anisotropic limbal chart, in metres."""
from math import sin,cos,pi,tau,exp,sqrt
from mathutils import Vector
import numpy as np
import bpy,random
from PeopleMesh import Surface
from Complexion import reshape,atlas,ramp,slope,put
from TownMaterials import png,tile_noise


def stroma(f):
    n=1024
    a=(np.arange(n,dtype='f')/n-.5)*39.
    x,z=np.meshgrid(a,a)
    r=np.hypot(x,z)
    theta=np.arctan2(z,x)
    rng=np.random.default_rng(11161)
    def fibres(count):
        u=(theta/tau+.5+.0021*np.sin(15*theta+.72*r))*count
        values=rng.uniform(-1,1,count)
        return values[np.floor(u).astype('i')%count]
    strands=.42*fibres(104)+.24*fibres(341)+.27*fibres(77)+.23*fibres(598)
    knots=np.sin(theta*46+np.cos(r*6+theta*7.3))
    blue=(1+strands+.106*knots)[...,None]*np.array([.102,.286,.432])
    inner=np.exp(-((r-3.39-.27*strands)/.73)**2)
    blue+=inner[...,None]*np.array([.227,.127,.043])
    blue*=1-.731*ramp(4.96,6.12,r)[...,None]
    pupil=ramp(2.49,2.70,r)
    blue=blue*pupil[...,None]+np.array([.022,.029,.046])*(1-pupil[...,None])
    amber=ramp(6.15,7.2,r)
    veins=np.exp(-np.abs(19*np.sin(theta*17+2.3*np.sin(theta*9)+r*.31)))
    sclera=np.array([.591,.561,.514])*(1-ramp(7.3,16,r)[...,None]*np.array([.182,.243,.258]))
    sclera-=np.array([.009,.083,.071])*veins[...,None]*ramp(7,14,r)[...,None]
    t=ramp(5.856,6.32,r)
    c=sclera*t[...,None]+blue*(1-t[...,None])
    occl=1.-.557*ramp(.76,5.43,z)-.149*ramp(9.2,16.4,r)
    c*=np.sqrt(occl)[...,None]
    # Geometry and actual lights provide the catch; no highlight is in the chart.
    h=.022*strands*(1-t)
    orm=np.dstack((occl,.185+.048*t,np.zeros_like(r)))
    m=put(f,'fjord-blue',c,slope(h),orm)
    m['antIrisDepth']=.503
    m['antPortraitResponse']=1.0
    s=m.node_tree.nodes['Principled BSDF']
    s.inputs['Coat Weight'].default_value=.964
    s.inputs['Coat Roughness'].default_value=.081
    s.inputs['Specular IOR Level'].default_value=.44
    return m


def eye_details(f):
    skin=Surface(f.skin)
    eyes=Surface(f.parts['eyeballs'])
    dark=f.paint('Sable mascara',(.013,.005,.004),.56)
    rose=f.paint('Waterline',(.404,.158,.136),.22)
    rose.node_tree.nodes['Principled BSDF'].inputs['Coat Weight'].default_value=.56
    rng=random.Random(2228)
    for sign in (-1,1):
        slices=[]
        for x in np.linspace(.013,.052,195):
            visible=[]
            for z in np.linspace(1.561,1.580,136):
                try:
                    a=eyes.front(sign*x,z,0)
                    if a.y<skin.front(sign*x,z,0).y:visible.append(a)
                except ValueError:pass
            if len(visible)>1:slices.append((visible[0],visible[-1]))
        if len(slices)<70:raise ValueError('Check eye aperture')
        print('Aperture mm',sign,[(round(q[0].x*1000,2),round(q[0].z*1000,2),round(q[1].z*1000,2))for q in slices[::36]])
        for upper in (0,1):
            pts=[sum((a[upper]for a in slices[j-2:j+3]),Vector())*.2 for j in range(2,len(slices)-2)]
            path=[p+Vector((0,-.00017,.00016 if upper else -.00012))for p in pts]
            width=[.00015+(.000586 if upper else .000147)*max(0,sin(pi*i/(len(path)-1)))**.46 for i in range(len(path))]
            hair=[(path,width,0)]
            amount=63 if upper else 33
            for j in range(amount):
                t=.028+.956*(j+rng.uniform(.16,.76))/amount
                q=path[min(len(path)-1,int(t*len(path)))]
                u=sign*(.0015+.0022*t)
                h=(.00192+.0048*t)*rng.uniform(.75,1.26)
                if not upper:h*=-.46
                lift=abs(h)
                line=[q+Vector((u*v,-lift*(v-.54*v*v),h*(.09*v+.91*v*v))) for v in (0,.32,.58,.81,1)]
                hair.append((line,[.000205,.00018,.000154,.000093,.000015],1))
            bone='blink_'+('l' if sign>0 else 'r') if upper else 'head'
            f.strokes(('Silk upper 'if upper else 'Soft lower ')+str(sign),hair,
                      [dark if upper else rose,dark],bone,5)
        # Brow fibres follow the outward arch. Match root pigment to the
        # sandy-blond hair instead of painting opaque lines on the brow.
        brows=[]
        for j in range(206):
            t=rng.uniform(0,1)
            x=.013+.034*t
            z=1.586+.0045*sin(pi*(t-.19))-.0008*t*t+rng.uniform(-.0017,.0011)*(1-.77*t)
            path=[]
            for q in (0,.33,.68,1):
                try:b=skin.front(sign*(x+.0037*q*(.65+t)),z+.0031*q*(1-t)-.0015*t*q*q,0)
                except ValueError:break
                path.append(b+Vector((0,-.0001-.00033*sin(q*pi),0)))
            if len(path)==4:brows.append((path,[.000021,.000079,.000064,.000012],0))
        f.strokes('Eyebrow '+str(sign),brows,[f.paint('Chestnut brow '+str(sign),(.137,.056,.023),.572)],'head',4)
    # Thin shadow in the mouth cavity. It stays behind the lip vermilion.
    path=[Vector((t,-.1337+.003*(t/.022)**2,1.5029+.0021*(t/.022)**2)) for t in np.linspace(-.022,.022,27)]
    f.strokes('Labial shadow',[(path,[.0024]*len(path),0)],[f.paint('Lip recess',(.092,.012,.015),.61)],'head',9)


def sculpt(f):
    for key in list(f.parts):
        if key not in ('skin','eyeballs','high-rise-indigo-denim','fitted-coffeehouse-shirt',
                       'shirt-cuff-l','shirt-cuff-r','leather-footwear','seams','tailoring',
                       'cuff-thread-l','cuff-thread-r','job-prop'):
            bpy.data.objects.remove(f.parts.pop(key),do_unlink=True)
    m=f.skin.data
    before=np.array([tuple(v.co) for v in m.vertices])
    for v in m.vertices:v.co=reshape(*v.co)
    m.update()
    lay=m.uv_layers.active.data
    # Same sRGB baseline on face edges, arms and exposed neck.
    face=atlas(f)
    body=f.paint('Apricot complexion',(.638,.348,.237),.521)
    body['antDiffuseWrap']=.301
    body['antPortraitResponse']=.86
    body.node_tree.nodes['Principled BSDF'].inputs['Specular IOR Level'].default_value=.31
    m.materials.clear()
    m.materials.append(body)
    m.materials.append(face)
    for poly in m.polygons:
        if poly.center.z<1.427 or abs(poly.center.x)>.145:
            continue
        poly.material_index=1
        for li in poly.loop_indices:
            x,y,z=before[m.loops[li].vertex_index]
            # Tuck the skin chart behind the temples rather than mirroring the face on the rear scalp.
            az=max(0,min(1,(y+.093)/.042))
            side=1 if x>=0 else -1
            u=x*(1-az)+side*.086*az
            if y>-.047:u=.087
            lay[li].uv=(.5+u/.192,(z-1.413)/.286)
    m.update()
    eye=f.parts['eyeballs'].data
    eye.materials.clear();eye.materials.append(stroma(f))
    for v in eye.vertices:v.co=reshape(*v.co)
    for i,l in enumerate(eye.loops):
        p=eye.vertices[l.vertex_index].co
        side=1 if p.x>0 else -1
        eye.uv_layers.active.data[i].uv=(.5+(p.x-side*.03109)/.039,.5+(p.z-1.57024)/.039)
    eye.update()
    eye_details(f)
