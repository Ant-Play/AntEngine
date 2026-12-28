"""Landmark registration and PBR authoring for the new Nora. Bind-space distances in metres."""
from pathlib import Path
import math,hashlib
import bpy
import numpy as np
from mathutils import Vector
from PeopleMesh import Surface,material
from Surface import image_pixels,packed,Surfaces
from TownMaterials import png,tile_noise

HERE=Path(__file__).resolve().parent
PITCH=.00016

def ramp(a,b,x):
    t=np.clip((x-a)/(b-a),0,1)
    return t*t*(3-2*t)

def put(f, name, color, normal, orm, old=None, both=False):
    files=[f.work/(name+'-'+role+'.png') for role in ('colour','normal','orm')]
    for p,d in zip(files,(color,normal,orm)):
        png(p,packed(d))
    m=old if old is not None else material('Nora '+name,'alder-creek.people.nora.material.'+name,(1,1,1),.5)
    m.use_backface_culling=not both
    f.maps.apply(m,None,files=files)
    return m

def slope(h):
    dx,dy=(np.roll(h,1,i)-np.roll(h,-1,i)for i in (1,0))
    return .5+.5*np.dstack((dx,dy,np.ones_like(dx)))/np.sqrt(1+dx*dx+dy*dy)[:,:,None]

def map_pixels(a,b):
    # Register to the topological eye corners, columella, lip seam and chin.
    x=np.abs(a)
    eye=np.exp(-((b-1.57)/.014)**2)
    lip=np.exp(-((b-1.509)/.019)**2)
    nose=np.exp(-((b-1.534)/.018)**2)
    scale=6.22+eye*(.09+1.21*(x-.029)/.018)*np.exp(-((x-.029)/.022)**4)
    scale+=.73*lip*np.exp(-(x/.033)**4)+.73*nose*np.exp(-(x/.018)**4)
    u=637.6+a*1000*scale
    v=np.interp(b,[1.434,1.468,1.486,1.502,1.509,1.517,1.528,1.538,1.55,1.565,1.570,1.575,1.585,1.645,1.692],
                  [1410,1194,1074,1005,951,909,831,762,684,578,531,491,426,65,-206])
    v+=lip*9*np.exp(-((x-.016)/.007)**2)
    return u,v

def sample(image,u,v):
    h,w=image.shape[:2]
    a=np.clip(u,0,w-1.001)
    b=np.clip(h-1-v,0,h-1.001)
    i,j=a.astype('i'),b.astype('i')
    s,t=(a-i)[...,None],(b-j)[...,None]
    return ((1-t)*((1-s)*image[j,i]+s*image[j,i+1])+t*((1-s)*image[j+1,i]+s*image[j+1,i+1])).astype('f')

def gaussian(a,n):
    # Bounded work memory. Keep the low frequencies separate from microstructure.
    for d in (1,2,4,8,16,32,64):
        if d>n:break
        for axis in (0,1):
            a=(np.roll(a,d,axis)+2*a+np.roll(a,-d,axis))*.25
    return a

def atlas(f):
    raw=image_pixels(HERE/'NoraGuide.png')
    if raw.shape[:2]!=(1254,1254):raise ValueError('Missing Nora projection source')
    n=1536
    rng=np.random.default_rng(191731)
    x,b=np.meshgrid((np.arange(n,dtype='f')/n-.5)*.192,1.413+np.arange(n,dtype='f')*.286/n)
    u,v=map_pixels(x,b)
    c=sample(raw,u,v)
    # The eye globe has its own surface and atlas. Do not project a second
    # pupil or baked catchlight into the tear duct or the mobile lid.
    dx=np.abs(u-637.6)-187
    eye_height=533-v+.029*dx
    t=np.clip(dx/90,-1,1)
    # Keep skin outside the photographed lid; extend its colour under the margin.
    up=32*np.maximum(0,1-t*t)**.64+5.
    lo=-27*np.maximum(0,1-t*t)**.65-4.
    hole=(1-ramp(84,100,np.abs(dx)))*ramp(lo-5,lo+1,eye_height)*(1-ramp(up-2,up+4,eye_height))
    fill=sample(raw,u,np.where(eye_height>1,533-up-9,533-lo+12))
    c=c+(fill-c)*hole[:,:,None]
    # Derive diffuse chroma from the scan without reapplying its broad falloff.
    y=c@np.array([.213,.715,.072],np.float32)
    ambient=gaussian(y,32)
    xabs=np.abs(x)
    lip=np.exp(-(xabs/.025)**6-((b-1.509)/.011)**4)
    brow=np.exp(-((xabs-.035)/.022)**4-((b-1.587)/.0072)**2)
    nostril=np.exp(-((xabs-.008)/.007)**2-((b-1.531)/.0031)**2)
    blush=np.exp(-((xabs-.043)/.016)**2-((b-1.55)/.018)**2)
    wide=1-np.clip(lip+brow+nostril,0,1)
    c*=np.clip(1+.38*(.617-ambient)*wide,.826,1.103)[:,:,None]
    c*=np.array([.968,.981,1.008],np.float32)
    c+=np.dstack((.008*blush,-.018*blush,-.018*blush))
    c+=lip[:,:,None]*np.array([.008,-.04,-.029],np.float32)
    # Fade out above hairline, behind the zygoma, under chin, and on the ear.
    width=np.interp(b,[1.445,1.467,1.48,1.50,1.55,1.588,1.627,1.676],
                    [.009,.012,.028,.043,.061,.063,.056,.012])
    coverage=(1-ramp(width-.01,width+.003,xabs))*ramp(1.46,1.483,b)*(1-ramp(1.631,1.646,b))
    base=np.array([.858,.645,.523],np.float32)
    noise=rng.standard_normal((n,n),dtype='f')
    base_rgb=base[None,None,:]*(1+.009*noise+.014*tile_noise(n,34,52,rng))[...,None]
    c=base_rgb+(c-base_rgb)*coverage[...,None]
    # Remove broad chart illumination but retain multi-scale pigment,
    # including freckles and follicle-scale colour variation.
    micro=tile_noise(n,372,505,rng)
    flecks=np.clip((micro-.484)*3.38,0,1)
    mid=np.clip(y-gaussian(y,8),-.059,.059)*coverage
    c+=mid[...,None]*.853
    c*=np.array([.954,.964,.998])
    c-=np.minimum(1,blush+.63*coverage)[...,None]*flecks[...,None]*np.array([.047,.066,.069])
    c-=np.exp(-((b-1.451)/.023)**2)[:,:,None]*np.array([.038,.024,.022])
    # Skin roughness and pore slopes are independent of pigmentation.
    pore=tile_noise(n,513,712,rng)
    detail=np.clip(y-gaussian(y,4),-.045,.045)
    spec=.512+.037*tile_noise(n,45,57,rng)+.023*noise
    spec-=.184*lip+.088*np.exp(-(x/.011)**2-((b-1.555)/.029)**2)
    spec-=.057*blush
    h=.025*noise+.052*pore+.295*detail*coverage+.039*lip*np.sin(2280*x+np.sin(730*b))
    ao=1-.168*np.exp(-((b-1.569)/.007)**2-((xabs-.031)/.016)**4)-.123*nostril
    m=put(f,'facial-skin',c,slope(h),np.dstack((ao,np.clip(spec,.31,.662),np.zeros_like(x))))
    m['antDiffuseWrap']=.344
    m['antPortraitResponse']=.91
    shader=m.node_tree.nodes['Principled BSDF']
    shader.inputs['Specular IOR Level'].default_value=.321
    shader.inputs['Subsurface Weight'].default_value=.134
    shader.inputs['Subsurface Scale'].default_value=.00115
    return m

def reshape(x,y,z):
    # Keep the entire orbital assembly registered, including the eyelash roots.
    u=abs(x); sign=1 if x>=0 else -1
    def bell(q,h,rx,rz):
        return math.exp(-((u-q)/rx)**2-((z-h)/rz)**2)
    front=max(0.,min(1.,(-y-.055)/.046))
    if z<1.418 or u>.137:return x,y,z
    jaw=bell(.052,1.491,.029,.031)
    cheek=bell(.043,1.545,.025,.021)
    eye=math.exp(-((u-.0295)/.024)**4-((z-1.570)/.018)**4)
    lip=math.exp(-(u/.032)**4-((z-1.51)/.017)**2)
    chin=bell(.0,1.477,.045,.025)
    nose=bell(.009,1.536,.012,.013)
    neck=math.exp(-((z-1.458)/.043)**2)
    w=x*(1-.078*neck)
    w+=sign*front*(+.00064*jaw+.0007*cheek+(.00142+.122*(u-.0295))*eye+
             .072*u*lip-.18*u*nose-.022*u*chin)
    depth=y+front*(.0031*chin+.0067*lip+.0023*bell(0,1.519,.021,.021)
                +.003*bell(.0,1.574,.019,.022)+.0015*cheek-.0031*eye+.0016*nose
                -.0039*bell(.048,1.517,.023,.031)+.0021*bell(.031,1.59,.023,.012))
    h=z+front*(-.0034*nose-.0057*lip-.0006*chin+
                 (.311*(z-1.5696)+.043*(u-.0295)+.0003)*eye)
    # Slightly flatter, closed lips with a softer smile and a continuous mandible.
    h-=.00176*front*bell(.021,1.512,.013,.015)
    return w,depth,h
