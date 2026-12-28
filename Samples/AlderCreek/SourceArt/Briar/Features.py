"""Shape landmarks in millimetres. Colour, height, roughness and tear film follow the new contours."""
from pathlib import Path
from math import exp,sin,cos,pi,tau,sqrt
import random,math
import numpy as np
import bpy
from mathutils import Vector
from PeopleMesh import Surface
from Complexion import put, ramp, slope, sample, gaussian
from TownMaterials import tile_noise
from Surface import image_pixels

def shape(v):
    x,y,h=v*1000
    if h<1425:return v.copy()
    sign=1 if x>=0 else -1
    a=abs(x)
    w=min(1.,max(0.,(-y-29)/73))
    w=w*w*(3.-2.*w)
    def g(cx,z,width,height):
        return exp(-((a-cx)/width)**2-((h-z)/height)**2)
    jaw=g(46,1497,23,29)
    eye=exp(-((a-31.2)/22.4)**4-((h-1570)/12.7)**4)
    bridge=g(0,1554,11,21)
    cheek=g(42,1549,22,22)
    chin=g(0,1476,32,18)
    lip=exp(-(a/31)**4-((h-1505)/15)**2)
    tip=g(4,1535,9,9)
    # Elevate the low facial third, round the chin, take volume out of the
    # mandibular angle, and support the cheek below the orbital rim.
    xx=x+sign*min(1,a/14)*(-3.01*jaw-.42*cheek-1.97*chin)
    xx+=w*sign*(.043*(a-31.5)*eye-.045*a*lip-.143*a*tip+.18*eye)
    eyeHeight=(h-1570)*.059-.023*(a-31.5)-.146
    z=h+g(1,1478,52,32)*4.37+g(43,1499,27,31)*3.87
    z+=w*(2.94*lip+1.7*tip+eyeHeight*eye-1.01*g(21,1507,8.7,11)
          +.54*g(26,1559,23,11)+.63*g(20,1588,16,11))
    # Soft philtrum and rounder lower lip. Retain a defined upper vermilion.
    dz=g(14,1512,24,16)
    yy=y+w*(2.35*chin+2.18*dz+1.87*lip-1.4*g(14,1492,22,11)
            +2.25*g(26,1586,22,9)-2.07*eye-1.15*cheek
            -1.89*bridge-1.38*tip-.62*g(26,1524,17,21)
            +.72*g(10,1532,8,6)+.04*x/39)
    xx+=sign*w*.47*g(33,1541,16,19)*(1 if x>0 else -.15)
    # Ease the inner and outer canthi into an almond rather than a slot.
    corner=max(0,min(1,(abs(a-31.2)-5.5)/8))
    z+=w*eye*(.093-.391*(h-1570)*corner*corner+.025*(a-31.2)*corner-.6*g(30,1565,7,3))
    yy+=w*(.461*g(30.4,1577.9,12.7,1.61)-.623*g(31,1576,13,1.16))
    z+=w*(.38*g(38,1585,19,11) if x>0 else -.23*g(21,1507,14,8))
    fit=exp(-((h-1456)/43)**2)
    xx*=1-.087*fit
    yy+=.004*fit*(y+41)
    return Vector((xx*.001,yy*.001,z*.001))

def line(x):
    # New lip seam, from the centre towards the mouth corner.
    return 1508.18+1.39*(abs(x)/21.)**1.71

def mapped_skin(f):
    n=1792
    rng=np.random.default_rng(2467)
    src=image_pixels(Path(__file__).resolve().parents[1]/'Redbird/NoraGuide.png')
    if src.shape[:2]!=(1254,1254):raise ValueError('Check the complexion guide')
    x,z=np.meshgrid((np.arange(n,dtype='f')/n-.5)*184,1420+np.arange(n,dtype='f')*267/n)
    a=np.abs(x)
    def g(i,j,p,q):return np.exp(-((a-i)/p)**2-((z-j)/q)**2)
    lips=np.exp(-(a/28)**6-((z-1508)/14.4)**2)
    nose=g(0,1536,15,16)
    orbital=np.exp(-((a-31)/21.5)**4-((z-1570)/12)**2)
    brows=g(32,1590,22,10)
    cheek=g(46,1544,19,14)
    # Landmark registration is specific to the sculpt; preserve local asymmetry.
    u=636+x*(6.08+.12*orbital+.51*nose+.74*lips)
    u+=np.sign(x)*orbital*((a-31.8)*.32-5.4)
    v=np.interp(z,[1445,1476,1480,1494,1508.2,1517,1526,1537,1549,1563,1570,1576,1584,1593,1617,1644,1688],
        [1427,1195,1151,1047,948,896,840,762,689,585,535,493,443,391,243,78,-219]).astype('f')
    v+=lips*(line(x)-1508.18)*2.84
    v+=np.where(x>0,2.,-1.)*brows+21.4*g(19,1588,19,10)+2.66*g(43,1588,18,9)
    # Remove the source iris and lashes inside the aperture. Preserve the
    # crease outside it. Eyelids, lashes and wetline are independent meshes.
    d=np.abs(u-637)-188
    top=529-.079*d-38*np.sqrt(np.clip(1-(d/97)**2,0,1))
    bottom=540-.069*d+30*np.sqrt(np.clip(1-(d/91)**2,0,1))
    remove=(1-ramp(89,109,np.abs(d)))*ramp(top-7,top+1,v)*(1-ramp(bottom-4,bottom+9,v))
    c=sample(src,u,v)
    skin=sample(src,u,np.where(v<531,top-14,bottom+15))
    c+=(skin-c)*remove[...,None]
    luminance=c@np.array([.213,.715,.072],np.float32)
    low=gaussian(luminance,32)
    fine=luminance-gaussian(luminance,6)
    lipmask=np.exp(-(a/23)**6-((z-1508)/9)**4)
    # Remove the baked broad falloff while retaining the colour of the blush,
    # eyelid and freckles. Avoid brightening the lash line and inner nostril.
    gain=np.clip(1+.615*(.676-low)*np.clip(1-lipmask-.84*brows-.7*orbital-.51*nose,.08,1),.88,1.146)
    c*=gain[...,None]*np.array([.967,1.011,1.056],np.float32)
    c+=cheek[...,None]*np.array([.022,-.006,.003])
    c+=lipmask[...,None]*np.array([.008,-.032,-.015])
    c+=np.clip(fine,-.051,.049)[...,None]*.332
    rose=g(32,1576,17,5.3)
    c-=rose[...,None]*np.array([.052,.074,.056])
    noseShadow=g(9,1533.7,4.8,2.48)
    c*=1-.087*noseShadow[...,None]
    # The collar and the face share the same colour at the jaw.
    limit=np.interp(z,[1454,1470,1480,1499,1519,1540,1560,1613,1634,1654],
                     [8,10,21,43,54,62,65,61,57,16])
    coverage=(1-ramp(limit-12,limit+3,a))*ramp(1466,1485,z)*(1-ramp(1629,1644,z))
    noise=rng.standard_normal((n,n),dtype='f')
    under=np.array([.826,.634,.542],np.float32)*(1+.008*noise+.009*tile_noise(n,36,52,rng))[...,None]
    c=under+(c-under)*coverage[...,None]
    c-=.019*g(0,1469,97,14)[...,None]
    c-=np.exp(-((z-1469)/22)**2)[...,None]*np.array([.057,.059,.046])
    # The lid crease runs just above the moving edge.
    crease=1578.77+.001*(a-31)-.022*(a-31.7)**2
    makeup=np.exp(-((z-crease)/1.29)**2-((a-31.7)/13.62)**6)
    c-=makeup[...,None]*np.array([.051,.067,.039])
    pore=tile_noise(n,601,621,rng)
    sheen=.486+.037*tile_noise(n,38,45,rng)+.028*noise-.129*lipmask-.015*cheek-.042*bridge_map(x,z)
    height=.017*noise+.032*pore+.168*fine+.041*lipmask*np.sin(2.14*x+np.cos(.82*z))
    occ=1-.16*g(30,1571,18,7)-.064*rose-.15*noseShadow
    m=put(f,'porcelain',c,slope(height),np.dstack((occ,np.clip(sheen,.267,.645),np.zeros_like(x))))
    m['antDiffuseWrap']=.308
    m['antPortraitResponse']=.92
    shader=m.node_tree.nodes['Principled BSDF']
    shader.inputs['Specular IOR Level'].default_value=.307
    shader.inputs['Subsurface Weight'].default_value=.117
    shader.inputs['Subsurface Scale'].default_value=.00091
    return m

def bridge_map(x,z):
    return np.exp(-(x/11)**2-((z-1551)/26)**2)

def iris(f):
    n=896
    rng=np.random.default_rng(867)
    x,z=np.meshgrid(*[(np.arange(n,dtype='f')/n-.5)*39.]*2)
    r=np.hypot(x,z);t=np.arctan2(z,x)
    def radial(m):
        values=rng.uniform(-1,1,m)
        q=((t/tau+.5)+.0029*np.sin(14*t+r*.946))*m
        i=np.floor(q).astype('i')
        return values[i%m]*(1-q+i)+values[(i+1)%m]*(q-i)
    strands=.61*radial(144)+.28*radial(246)+.29*radial(383)+.31*radial(57)
    blue=np.array([.158,.328,.429],np.float32)*(1+strands*.876)[...,None]
    ring=np.exp(-((r-3.63-.385*strands)/.69)**2)
    blue+=ring[...,None]*np.array([.238,.153,.083])
    blue+=.049*np.sin(t*37+3*r)[...,None]*np.exp(-((r-4.7)/1.5)**2)[...,None]
    blue*=1-.71*ramp(4.79,6.13,r)[...,None]
    # A warm collarette breaks up the inner ring. Keep the central pupil
    # free of reflected lighting: reflections belong to the clear layer.
    ridge=np.exp(-((r-3.01+.126*strands+.091*np.sin(t*23))/.135)**2)
    blue+=ridge[...,None]*np.array([.121,.081,.037])
    blue+=.05*np.cos(r*3.82+2*np.cos(t*45))[...,None]*np.exp(-((r-4.19)/.79)**2)[...,None]
    pupil=ramp(2.476,2.776,r)
    blue=blue*pupil[...,None]+np.array([.016,.024,.046])*(1-pupil[...,None])
    sclera=np.array([.644,.606,.569])*(1-ramp(6.2,14,r)[...,None]*np.array([.182,.235,.244]))
    veins=np.exp(-np.abs(14*np.sin(t*19+2.74*np.sin(t*7)+r*.7)))
    sclera-=np.array([.016,.067,.054])*veins[...,None]*ramp(8,13,r)[...,None]
    k=ramp(6.04,6.53,r)
    color=blue+(sclera-blue)*k[...,None]
    ao=1-.512*ramp(-.48,4.83,z)-.179*ramp(7,15,r)
    color*=np.sqrt(ao)[...,None]
    m=put(f,'lake',color,slope(.021*strands*(1-k)),np.dstack((ao,.167+.109*k,np.zeros_like(k))))
    m['antIrisDepth']=.634
    m['antPortraitResponse']=1.
    pr=m.node_tree.nodes['Principled BSDF']
    pr.inputs['Coat Weight'].default_value=1.
    pr.inputs['Coat Roughness'].default_value=.064
    pr.inputs['Specular IOR Level'].default_value=.43
    return m

def set_uv(f):
    mesh=f.skin.data
    layer=mesh.uv_layers.active.data
    for p in mesh.polygons:
        if p.material_index!=1:continue
        for i in p.loop_indices:
            point=mesh.vertices[mesh.loops[i].vertex_index].co
            a,y,z=point*1000
            t=min(1,max(0,(y+108)/58))
            t=t*t*(3-2*t)
            u=a*(1-t)+(1 if a>0 else -1)*84*t
            if y>-52:u=85
            layer[i].uv=(.5+u/184.,(z-1420)/267.)
    mesh.update()
    eyes=f.parts['eyeballs'].data
    for i,l in enumerate(eyes.loops):
        x,_,z=eyes.vertices[l.vertex_index].co*1000
        s=1 if x>0 else -1
        eyes.uv_layers.active.data[i].uv=(.5+(x-s*31.54)/39,.5+(z-1570.81)/39)
    eyes.update()

def ocular_rim(f):
    face=Surface(f.skin);eye=Surface(f.parts['eyeballs'])
    brown=f.paint('Espresso liner',(.012,.004,.002),.493)
    rose=f.paint('Rose wetline',(.419,.174,.122),.179)
    rose.node_tree.nodes['Principled BSDF'].inputs['Coat Weight'].default_value=.671
    brow=f.paint('Umber brow',(.137,.064,.029),.524)
    rng=random.Random(6162)
    for side in (-1,1):
        sign='l' if side==1 else 'r'
        samples=[]
        for x in np.linspace(.014,.051,169):
            def opened(z):
                try:
                    pt=eye.front(side*x,z,0)
                    if pt.y<face.front(side*x,z,0).y:return pt
                except ValueError:pass
            visible=[pt for z in np.linspace(1.559,1.582,101) if (pt:=opened(z)) is not None]
            if len(visible)>1:
                refined=[]
                for q,j in [(visible[0],-1),(visible[-1],1)]:
                    h=.00014
                    for _ in range(6):
                        test=opened(q.z+j*h)
                        if test is not None:q=test
                        h*=.5
                    refined.append(q)
                samples.append(refined)
        assert len(samples)>92,(sign,len(samples))
        print('Opening',sign,[(round(a.x*1000,2),round(a.z*1000,2),round(b.z*1000,2))for a,b in samples[::18]])
        for top in (0,1):
            pts=[sum((pair[top]for pair in samples[k-2:k+3]),Vector())*.2 for k in range(2,len(samples)-2)]
            path=[]
            for pt in pts:
                try:sk=face.front(pt.x,pt.z+(.00027 if top else -.00022),0)
                except ValueError:sk=pt
                path.append(Vector((pt.x,min(sk.y,pt.y)-.000146,pt.z+(.00012 if top else -.000083))))
            weights=np.linspace(.01,.99,len(path))
            items=[(path,[.000138+(.000602 if top else .0002)*sin(pi*v)**.62 for v in weights],0)]
            if top:
                # A tapered flick runs out over the actual outer canthus.
                curve=[]
                for j in range(19):
                    t=j/18
                    k=path[-23]
                    pt=face.front(k.x+side*t*.00874,k.z+.0012*t+.0026*t*t,0)
                    curve.append(Vector((pt.x,min(pt.y-.00022,k.y+.0036*t),pt.z)))
                items.append((curve,[.00054*(1-j/18)+.000018 for j in range(19)],1))
            num=104 if top else 42
            for j in range(num):
                t=.058+.933*(j+rng.random())/num
                anchor=path[min(len(path)-1,int(t*len(path)))]
                arc=sin(t*pi)**.61
                span=(.00186+.00441*arc+.0013*t)*rng.uniform(.76,1.24)
                if not top:span*=.54
                flare=(.00861*t-.00244)+rng.uniform(-.00065,.00065)
                if not top:flare*=.67
                path2=[anchor+Vector((side*flare*v,-span*(1.352*v-.711*v*v),span*(.04*v+.787*v*v)*(1 if top else -.87)))
                     for v in (0,.2,.4,.63,.814,1)]
                rad=rng.uniform(.000079,.00015)*(1 if top else .64)
                items.append((path2,[rad*v for v in (1.,1.,.91,.67,.36,.06)],1))
            f.strokes(('Upper lashes ' if top else 'Water margin ')+sign,items,
                    [brown if top else rose,brown],'blink_'+sign if top else 'head',5)
        browlines=[]
        for i in range(245):
            t=rng.random()
            x=.0132+.0348*t
            z=1.5876+.0029*sin((t-.156)*pi)-.00101*t*t+rng.uniform(-.00199,.00111)*(1-.647*t)
            path=[face.front(side*(x+(.0015+.0028*t)*q),z+.00184*q*(1-t)-.00128*q*q*t,.000183*sin(pi*q))
                 for q in (0,.33,.66,1)]
            browlines.append((path,[.000035,.000066,.000046,.000011],0))
        f.strokes('Brow '+sign,browlines,[brow],'head',4)
    # A closed, deeply recessed mouth backing prevents light through the lip slit.
    seam=f.paint('Lip part',(.047,.004,.003),.596)
    x=np.linspace(-.0238,.0238,56)
    points=[Vector((q,-.1281+.0027*(q/.024)**2,.001*line(q*1000))) for q in x]
    f.strokes('Mouth recess',[(points,[.0032]*len(x),0)],[seam],'head',8)

def model(f):
    for ob in (f.skin,f.parts['eyeballs']):
        for v in ob.data.vertices:v.co=shape(v.co)
        ob.data.update()
    face=f.skin.data
    face.materials[1]=mapped_skin(f)
    eye=f.parts['eyeballs'].data
    eye.materials[0]=iris(f)
    for v in eye.vertices:
        x,y,z=v.co*1000
        if y< -118:
            r=(abs(x)-31.72)**2+(z-1570.56)**2
            v.co.y-=.000469*exp(-r/34)
    eye.update()
    set_uv(f)
    ocular_rim(f)
    eye.update()
