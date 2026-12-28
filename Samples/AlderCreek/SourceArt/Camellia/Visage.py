"""Adult portrait with soft mid-face planes, almond eye openings and a new brow contour."""
from math import exp,pi,sin,cos,tau
from pathlib import Path
from random import Random
import bpy,numpy as np
from mathutils import Vector
from PeopleMesh import Surface
from Complexion import sample,put,gaussian,slope,ramp
from TownMaterials import tile_noise
from Surface import image_pixels

def reshape(point):
    x,y,z=point*1000
    if z<1434:return point.copy()
    a=abs(x)
    side=1 if x>0 else -1
    def g(h,v,w,d):
        return exp(-((a-h)/w)**2-((z-v)/d)**2)
    front=min(1,max(0,(-y-30)/71))
    front=front*front*(3-2*front)
    ocular=exp(-((a-31)/22.6)**4-((z-1570)/13.3)**4)
    chin=g(0,1486,39,24)
    jaw=g(45,1506,25,33)
    malar=g(45,1542,18,21)
    lip=exp(-(a/30)**4-((z-1508)/11.7)**2)
    tip=g(6,1535,12,12)
    ala=g(13,1534,7,8)
    # Narrow the mandible towards the chin; keep the cheekbone supported.
    nx=x+side*min(1,a/17)*(-1.481*jaw-1.013*chin-.452*malar)
    nx+=front*side*((.124*(a-31)+.293)*ocular-.054*a*lip-.053*a*tip-.53*ala)
    ny=y+front*(2.41*tip+.967*g(0,1556,10,16)+1.46*g(0,1518,14,11)
                     -.81*chin-.91*malar-.86*g(26,1527,12,20)
                     -.524*ocular+.515*g(31,1588,25,11)-.712*g(31,1576,19,1.624)+.486*g(33,1579,18,1.42)
                     +1.176*lip-.09*g(9,1501,8,4))
    height=2.13*chin+.91*g(48,1496,19,21)-.53*tip-.348*g(18,1510,9,10)
    height+=ocular*(.106*(z-1570)+.017*(a-31)-.293)
    # Lift the centre of the upper lid slightly more than its outer edge.
    height+=-.285*g(30,1575,8,4)-.37*g(40,1578,6,4)+.177*g(31,1565,12,5)
    height+=.366*g(21,1586,12,11)+(.391 if side>0 else -.198)*g(25,1510,9,7)
    return Vector((nx,ny,z+front*height))*.001

def arch(a):
    return 1585.45+1.11*np.sin((a-21.)*.095)-.0081*(a-32.)**2

def pigment(f):
    # Separate broad complexion and anatomical gradients from fine skin detail.
    # The supplied project guide contributes colour variation only; no eye or
    # eyebrow is projected on the head. All quantities on the chart are mm.
    src=image_pixels(Path(__file__).resolve().parents[1]/'Redbird/NoraGuide.png')
    n=1792
    x,z=np.meshgrid((np.arange(n,dtype='f')/n-.5)*184,1420+np.arange(n,dtype='f')*267/n)
    rng=np.random.default_rng(216)
    a=np.abs(x)
    def g(i,j,w,h):return np.exp(-((a-i)/w)**2-((z-j)/h)**2)
    eye=g(31,1570,21,10.7)
    cheek=g(43,1547,19,15)
    lip=np.exp(-(a/22.7)**6-((z-1508.6)/8.09)**4)
    u=636.8+x*(6.26+1.024*g(10,1509,22,13)+.97*g(7,1534,12,11))
    v=np.interp(z,[1442,1478,1491,1500,1508.5,1515,1523,1536,1548,1564,1570,1580,1600,1642,1681],
                  [1419,1191,1071,1007,948,903,857,765,698,572,534,463,331,102,-202]).astype('f')
    natural=sample(src,u,v)
    # Sample bare skin in an adjacent strip beneath the orbital opening.
    margin=sample(src,u,684+18*np.sin(.081*a)-3.2*(z-1570))
    margin=gaussian(margin,4)
    replace=(1-ramp(20,30,abs(a-32)))*ramp(1557,1566,z)*(1-ramp(1594,1604,z))
    natural+=(margin-natural)*replace[...,None]
    y=natural@np.array([.213,.715,.072],np.float32)
    low=gaussian(y,32)
    fine=np.clip(y-gaussian(y,8),-.064,.064)
    near=np.clip(.3*(.69-low),-.16,.13)
    noise=rng.standard_normal((n,n),dtype='f')
    mottling=tile_noise(n,56,61,rng)
    base=np.array([.808,.607,.527],np.float32)*(1+.0064*noise+.012*mottling)[...,None]
    mask=np.minimum(1.,.581+.283*lip+.314*g(7,1533,14,7))
    natural=(natural*(1+near[...,None]))*np.array([.978,1.002,1.064])
    rgb=base+(natural-base)*mask[...,None]+.416*fine[...,None]
    # The flush at the cheek, soft plum lid and tapered brow have independent masks.
    rgb+=cheek[...,None]*[.033,-.027,-.003]
    rgb+=g(0,1539,11,11)[...,None]*[.026,-.019,-.014]
    rgb-=g(30,1575,21,8)[...,None]*[.113,.151,.133]
    rgb-=g(30,1564,16,3.2)[...,None]*[.018,.049,.045]
    rgb+=g(28,1561.4,10,2.55)[...,None]*[.023,.017,.014]
    lid=1579.12-.0244*(a-32.6)**2
    crease=np.exp(-((z-lid)/.781)**2-((a-32.8)/13.512)**6)
    rgb-=crease[...,None]*[.131,.162,.14]
    outer=g(39,1572,10.3,4.81)
    rgb-=outer[...,None]*[.084,.091,.069]
    shadow=np.exp(-((z-(1575.29-.034*(a-32.9)**2))/1.57)**2-((a-32.6)/14.8)**6)
    rgb-=shadow[...,None]*[.158,.123,.093]
    browWidth=np.clip(3.54-.064*(a-17),.61,2.31)
    brow=ramp(10,19,a)*(1-ramp(42,51,a))*np.exp(-np.abs((z-arch(a))/browWidth)**2.19)
    brow*=np.clip(.524+.093*mottling+.111*np.sin(x*11.37+z*2.7),.24,.77)
    rgb+=(np.array([.206,.107,.087])-rgb)*brow[...,None]
    nose=g(8,1532,3.4,1.51)
    rgb-=nose[...,None]*[.093,.093,.084]
    # Delicate rose tint and a shaded lip seam. The highlight is lit by the scene.
    rgb+=lip[...,None]*[-.006,-.059,-.022]
    rgb-=np.exp(-((z-1508.9-.002*a*a)/1.39)**2-(a/18.2)**6)[...,None]*[.081,.067,.059]
    edge=np.interp(z,[1450,1479,1493,1512,1545,1574,1617,1648],[1,19,38,53,62,61,57,7])
    cover=ramp(1469,1487,z)*(1-ramp(edge-9,edge+1,a))*(1-ramp(1621,1646,z))
    rgb=base+(rgb-base)*cover[...,None]
    rgb-=g(0,1467,70,20)[...,None]*[.061,.065,.057]
    pore=tile_noise(n,597,677,rng)
    height=.0124*noise+.028*pore+.121*fine+.036*lip*np.sin(1.972*x+np.sin(.88*z))
    rough=.504+.016*noise+.039*mottling-.097*lip-.046*g(0,1548,9,23)-.03*cheek
    occlusion=1-.179*eye-.147*nose-.137*crease-.019*abs(pore)
    mat=put(f,'porcelain',rgb,slope(height),np.dstack((occlusion,rough,np.zeros_like(x))))
    mat['antDiffuseWrap']=.353
    mat['antPortraitResponse']=.946
    pr=mat.node_tree.nodes['Principled BSDF']
    pr.inputs['Specular IOR Level'].default_value=.28
    pr.inputs['Subsurface Weight'].default_value=.158
    pr.inputs['Subsurface Scale'].default_value=.00124
    return mat

def irides(f):
    rng=np.random.default_rng(775)
    n=1024
    x,z=np.meshgrid(*[(np.arange(n,dtype='f')/n-.5)*39]*2)
    r=np.hypot(x,z)
    t=np.arctan2(z,x)
    def fibres(count):
        p=(t/tau+.5+.00176*np.sin(19*t+1.1*r))*count
        v=rng.uniform(-1.,1.,count)
        i=np.floor(p).astype('i')
        return v[i%count]*(1-p+i)+v[(i+1)%count]*(p-i)
    pigment=.478*fibres(113)+.319*fibres(259)+.191*fibres(473)+.279*fibres(53)
    radius=r+.109*pigment
    blue=np.array([.138,.239,.326])*(1+.864*pigment)[...,None]
    blue+=np.exp(-((radius-4.48)/1.209)**2)[...,None]*[.096,.126,.124]
    gold=np.exp(-((r-3.51-.361*pigment)/.48)**2)
    blue+=gold[...,None]*[.176,.125,.074]
    blue+=((.73+.31*pigment)*np.exp(-((r-5.15)/.871)**2)*(1-ramp(-3,2,z)))[...,None]*[.117,.145,.147]
    limbus=ramp(5.78,6.76,radius)
    blue+=(np.array([.056,.071,.109])-blue)*limbus[...,None]
    pupil=1-ramp(3.079,3.36,radius)
    blue+=(np.array([.021,.026,.039])-blue)*pupil[...,None]
    sclera=np.array([.554,.514,.505])*(1-ramp(7.,15,r)[...,None]*[.124,.236,.212])
    white=ramp(6.55,7.03,r)
    color=blue+(sclera-blue)*white[...,None]
    occlusion=1-.621*ramp(-1.91,5.37,z)-.199*ramp(9.6,17.2,r)
    color*=np.sqrt(occlusion)[...,None]
    mat=put(f,'lake',color,slope(.018*pigment*(1-white)*(1-pupil)),
            np.dstack((occlusion,.174+.137*white,np.zeros_like(r))))
    mat['antIrisDepth']=.493
    mat['antPortraitResponse']=1.
    shader=mat.node_tree.nodes['Principled BSDF']
    shader.inputs['Coat Weight'].default_value=1.
    shader.inputs['Coat Roughness'].default_value=.052
    shader.inputs['Specular IOR Level'].default_value=.41
    return mat

def makeup(f):
    skin=Surface(f.skin)
    eyes=Surface(f.parts['eyeballs'])
    black=f.paint('Ebony lash',(.008,.004,.005),.451)
    plum=f.paint('Plum lid',(.059,.018,.014),.446)
    line=f.paint('Wet lid',(.346,.137,.126),.184)
    line.node_tree.nodes['Principled BSDF'].inputs['Coat Weight'].default_value=.68
    brow=f.paint('Walnut brow',(.039,.016,.014),.581)
    rng=Random(6505)
    for side in (-1,1):
        sign='l' if side==1 else 'r'
        slices=[]
        for x in np.linspace(.014,.051,185):
            def at(z):
                try:
                    p=eyes.front(side*x,z,0)
                    if p.y<skin.front(side*x,z,0).y:return p
                except ValueError:pass
            found=[p for z in np.linspace(1.559,1.581,109) if (p:=at(z)) is not None]
            if len(found)<2:continue
            pair=[]
            for p,s in ((found[0],-1),(found[-1],1)):
                h=.000115
                for i in range(6):
                    test=at(p.z+s*h)
                    if test is not None:p=test
                    h*=.5
                pair.append(p)
            slices.append(pair)
        if len(slices)<98:raise ValueError('Insufficient eye coverage')
        for top in (0,1):
            path=[]
            for i in range(2,len(slices)-2):
                p=sum((a[top]for a in slices[i-2:i+3]),Vector())*.2
                dz=.000319 if top else -.000247
                q=skin.front(p.x,p.z+dz,0)
                path.append(Vector((p.x,min(q.y,p.y)-.00017,p.z+dz*.47)))
            lengths=np.linspace(.01,.99,len(path))
            widths=[.00008+(.000792 if top else .000201)*sin(pi*t)**.54*(.644+.77*t)for t in lengths]
            items=[(path,widths,1 if top else 2)]
            if top:
                p=path[-18]
                wing=[]
                for t in np.linspace(0,1,21):
                    q=skin.front(p.x+side*.0067*t,p.z+.001713*t+.00063*t*t,0)
                    wing.append(Vector((q.x,min(p.y+.005*t,q.y-.00023),q.z)))
                items.append((wing,[.00065*(1-t**1.38)+.000015 for t in np.linspace(0,1,21)],0))
            count=108 if top else 44
            for j in range(count):
                t=.031+.962*(j+rng.random())/count
                p=path[round(t*(len(path)-1))]
                flare=.00655*t-.00242+rng.uniform(-.00073,.00073)
                length=(.0013+.00396*sin(pi*t)**.61+.00125*t)*rng.uniform(.71,1.32)
                if not top:length*=.498;flare*=.62
                points=[p+Vector((side*flare*b,-length*(1.41*b-.755*b*b),
                        length*(.21*b+.602*b*b)*(1 if top else -.83))) for b in (0,.221,.46,.73,.88,1)]
                w=rng.uniform(.000088,.000154)*(1 if top else .581)
                items.append((points,[w*k for k in (1,1,.9,.587,.371,.065)],0))
            f.strokes(('upper-lashes-' if top else 'water-margin-')+sign,items,[black,plum,line],
                      ('blink_'+sign) if top else 'head',5)
        tufts=[]
        for k in range(308):
            t=rng.random()
            x=13.1+34.67*t
            v=arch(x)+rng.uniform(-1.94,1.42)*(1-.648*t)
            tufts.append(([skin.front(side*(x+(1.12+2.62*t)*q)*.001,
                    (v+1.08*(1-t)*q-1.29*t*q*q)*.001,.00022*sin(q*pi)) for q in (0,.32,.71,1)],
                    [.000022,.000049,.000042,.000009],0))
        f.strokes('brow-'+sign,tufts,[brow],'head',4)
    pts=[Vector((x*.001,(-127.+.0071*x*x)*.001,1.5094))for x in np.linspace(-22,22,54)]
    f.strokes('Mouth recess',[(pts,[.00334]*len(pts),0)],[f.paint('Vermilion seam',(.044,.002,.004),.53)],'head',8)

def sculpt(f):
    from Features import set_uv
    skin=f.skin.data;eyes=f.parts['eyeballs'].data
    for mesh in (skin,eyes):
        for v in mesh.vertices:v.co=reshape(v.co)
        mesh.update()
    # Replace whole material graphs to keep exactly one set of texture links.
    skin.materials[1].name='Archived face'
    eyes.materials[0].name='Archived iris'
    skin.materials[1]=pigment(f)
    eyes.materials[0]=irides(f)
    body=skin.materials[0]
    tone=tuple(((x+.055)/1.055)**2.4 for x in (.808,.607,.527))+(1.,)
    body.diffuse_color=tone
    body.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value=tone
    body.node_tree.nodes['Principled BSDF'].inputs['Roughness'].default_value=.508
    body['antDiffuseWrap']=.353
    body['antPortraitResponse']=.946
    set_uv(f)
    for i,l in enumerate(eyes.loops):
        x,_,z=eyes.vertices[l.vertex_index].co*1000
        s=1 if x>0 else -1
        eyes.uv_layers.active.data[i].uv=(.5+(x-s*31.64)/39,.5+(z-1570.61)/39)
    eyes.update()
    makeup(f)
