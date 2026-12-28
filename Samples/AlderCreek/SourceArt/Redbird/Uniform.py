"""Made-to-fit lunch counter uniform. Coordinates are in the neutral garment pose."""
from math import cos,sin,pi,exp,sqrt,tau
from mathutils import Vector
import numpy as np
import bpy,bmesh
from PeopleMesh import Surface,make_object,bind_skin
from CoachSurface import samples,arc
from Panels import Panel
from Coupe import typesetter
from Complexion import put,slope
from TownMaterials import tile_noise

def textile(f,name,base,seed,rough=.617):
    n=1024
    rng=np.random.default_rng(seed)
    x,z=np.meshgrid(*[np.arange(n,dtype='f')/n]*2)
    yarn=np.sin(2*pi*301*x)*np.cos(2*pi*285*z)
    twill=np.sin(2*pi*(163*x-221*z))
    warp=tile_noise(n,132,16,rng)
    dye=tile_noise(n,28,32,rng)
    lint=rng.standard_normal((n,n),dtype='f')
    gain=1+.078*yarn+.055*twill+.027*warp+.022*dye+.039*lint
    color=np.array(base,np.float32)*gain[...,None]
    normal=slope(.066*yarn+.064*twill+.022*lint+.046*warp)
    orm=np.dstack((.94+.06*warp,rough+.05*twill+.057*dye,np.zeros_like(x)))
    m=put(f,name,color,normal,orm,both=True)
    m['antFabricSheen']=.283
    return m

def smooth(a,b,t):
    v=max(0,min(1,(t-a)/(b-a)))
    return v*v*(3-2*v)

def fit(x,y,z):
    def exp1(dist,scale):return exp(-(dist/scale)**2)
    ax=abs(x)
    # Preserve the shoulder and sleeve head; carry fullness into the underbust
    # with an eased side dart and a gathered waist.
    torso=1-smooth(.133,.201,ax)
    bust=exp1(z-1.228,.103)*torso
    waist=exp1(z-1.051,.064)*torso
    front=1-smooth(-.114,-.047,y)
    pad=exp1(ax-.079,.071)
    depth=y+.0165*waist*front
    depth-=front*(.016+.032*pad)*bust
    depth+=.007*front*exp1(ax,.022)*bust
    depth+=front*(.004*exp1(z-1.115,.034)+.0028*sin(178*z+ax*16)*waist)
    depth+=.009*bust*(1-front)
    xi=x*(1-.104*waist+.041*bust)
    # Fix the high rear neckline over the shoulder blades.
    depth+=.002*smooth(1.345,1.399,z)*smooth(-.026,.034,y)*torso
    level=1-smooth(1.061,1.101,z)
    if level and abs(x)<.196:
        a=np.arctan2(x,-y-.041)
        xx,yy,_=skirt_point(a,1.059,.005+.003*sin(7*a))
        xi+=(xx-xi)*level
        depth+=(yy-depth)*level
    return xi,depth,z

def trim(obj,accept):
    bm=bmesh.new();bm.from_mesh(obj.data)
    remove=[v for v in bm.verts if accept(*v.co)]
    bmesh.ops.delete(bm,geom=remove,context='VERTS')
    bm.to_mesh(obj.data);bm.free()
    obj.data.update()

def assemble(f,p,tag,weight):
    uv=[]
    for face,(_,_,coords) in zip(p.faces,p.styles):
        if coords is None:
            v=[Vector(p.vertices[k])for k in face]
            normal=(v[1]-v[0]).cross(v[2]-v[0])
            a,b=((1,2),(0,2),(0,1))[max(range(3),key=lambda i:abs(normal[i]))]
            coords=[(q[a]/p.period,q[b]/p.period)for q in v]
        uv.append(coords)
    obj=make_object(tag,f.stable+'.'+tag,f.export,p.vertices,p.faces,uv,p.materials,[s[0] for s in p.styles])
    obj.data.uv_layers.active.name=f.uv
    for face,(_,smooth,_)in zip(obj.data.polygons,p.styles):
        face.use_smooth=smooth
    bind_skin(obj,f.rig,[weight(Vector(v)) for v in p.vertices])
    return obj

def interpolate(profile,z):
    # Cubic Hermite between stations. Tangents are clamped at local extrema.
    idx=next((j for j in range(len(profile)-1)if profile[j+1][0]>=z),len(profile)-2)
    a,b=profile[idx:idx+2];t=max(0,min(1,(z-a[0])/(b[0]-a[0])))
    def tangent(i,j):
        if not 0<i<len(profile)-1:return 0.
        u,v,w=profile[i-1:i+2]
        l=(v[j]-u[j])/(v[0]-u[0]);r=(w[j]-v[j])/(w[0]-v[0])
        return (2*l*r/(l+r)) if l*r>0 else 0.
    return tuple(a[j]+(b[j]-a[j])*t*t*(3-2*t)+(b[0]-a[0])*t*(1-t)*
                 ((1-t)*tangent(idx,j)-t*tangent(idx+1,j)) for j in range(1,len(a)))

# Half width, front and rear distances relative to the hip. Both silhouette and
# seam position are controlled independently at the waist and seat.
STATIONS=[(.508,.219,.128,.087),(.584,.211,.131,.083),
    (.679,.206,.145,.093),(.754,.208,.149,.114),(.809,.211,.144,.136),
    (.864,.204,.134,.139),(.916,.18,.138,.118),(.976,.143,.144,.078),
    (1.028,.118,.144,.049),(1.061,.114,.142,.041)]

def skirt_point(angle,z,ease=0):
    width,front,rear=interpolate(STATIONS,z)
    u,v=sin(angle),-cos(angle)
    fold=(.00328*sin(17*angle+.61*sin(7*z))+.0029*sin(11*angle+z*5)+
          .0016*sin(angle*23-14*z))*(.21+.79*(1-smooth(.552,.88,z)))
    seat=exp(-((z-.847)/.082)**2)
    x=u*(width+ease+fold)
    y=v*((front+rear)*.5+ease+fold)+(rear-front)*.5
    y+=seat*smooth(.63,.97,v)*(.007-.018*exp(-(x/.032)**2))
    z+=.0021*sin(5*angle-.34)*(1-smooth(.51,.715,z))
    return x,y,z

def bodice(f):
    shirt=f.parts['fitted-coffeehouse-shirt']
    for k in ('tailoring','seams'):
        bpy.data.objects.remove(f.parts.pop(k),do_unlink=True)
    for k in ('fitted-coffeehouse-shirt','skin'):
        obj=f.parts[k]
        for v in obj.data.vertices:
            x,y,z=v.co
            if z<1.416 and abs(x)<.207:
                if k=='skin' and z<1.111:
                    if abs(x)<.174:v.co.x*=.821;v.co.y=-.044+.746*(y+.044)
                else:
                    v.co=fit(x,y,z)
                if k=='skin' and z>1.334 and y>-.014:
                    v.co.y-=.016*smooth(-.014,.031,y)*(1-smooth(1.4,1.442,z))
                    v.co.x*=1-.099*exp(-((z-1.392)/.028)**2)
        obj.data.update()
    trim(shirt,lambda x,y,z:z<1.007)
    shirt.data.materials[0]=f.green
    for k in ('shirt-cuff-l','shirt-cuff-r','cuff-thread-l','cuff-thread-r'):
        obj=f.parts[k]
        middle=sum((v.co for v in obj.data.vertices),Vector())/len(obj.data.vertices)
        direction=Vector((1 if k.endswith('l')else -1,0,-1)).normalized()
        for v in obj.data.vertices:
            v.co+=.153*(v.co-middle)+.003*direction
        obj.data.update()
    for k in ('shirt-cuff-l','shirt-cuff-r'):
        obj=f.parts[k]
        for j in range(len(obj.data.materials)):
            obj.data.materials[j]=f.ivory if j==0 else f.wine
    # Remove the portion of the upper torso hidden by the collar stand.
    # A side gap in the old shirt exposed a wedge of shoulder.
    trim(f.skin,lambda x,y,z:.061<abs(x)<.121 and 1.365<z<1.397 and y>-.021)
    # A tailored waistband covers the shirt turn-under. Preserve the original
    # lower-leg weights and shoe contact points below the hem.
    tights=f.parts['high-rise-indigo-denim']
    trim(tights,lambda x,y,z:z>.671)
    tights.data.materials[0]=textile(f,'graphite-knit',(.317,.248,.201),97,.644)
    for v in tights.data.vertices:
        s=1 if v.co.x>=0 else -1
        x,y,z=v.co
        c=s*(.132+.038*(.62-z))
        v.co.x=c+(x-c)*(.79+.18*smooth(.138,.322,z))
        v.co.y=-.032+(y+.032)*(.818+.157*smooth(.269,.462,z))
        # Give the leg a continuous clearance envelope inside the hem.
        h=smooth(.411,.523,z)
        width,front,rear=interpolate(STATIONS,max(.508,z))
        cy=(rear-front)*.5
        rx=v.co.x/width
        ry=(v.co.y-cy)/((front+rear)*.5)
        shrink=1-h*max(0.,1-.825/max(.001,sqrt(rx*rx+ry*ry)))
        v.co.x*=shrink
        v.co.y=cy+(v.co.y-cy)*shrink
    tights.data.update()
    return Surface(shirt)

def trim_front(f,body):
    p=Panel('Dressmaker','buttons',.189)
    def at(x,z,offset=.0031):
        try:q=body.front(x,z,0)
        except ValueError:return (x,-.114,z)
        return x,q.y-offset,z
    # Double-layer collar and turned lapels following the actual chest.
    for s in (-1,1):
        def point(t,v):
            x=s*(.038+.049*t-.031*t*t+.046*v*(1-.5*t))
            z=1.407-.135*t-.016*v-.017*sin(t*pi)
            x*=1-.782*t**3
            return at(x,z,.0055+.0036*sin(v*pi))
        p.sheet(samples(0,1,27),samples(0,1,7),point,(0,-1,0),f.ivory)
        for v in (.035,.946):
            p.sweep([point(t,v)for t in samples(0,1,35)],.00176,f.wine,7)
        # Darts from the side and restrained piping on the front seams.
        p.sweep([at(s*(.091-.037*t),1.25-.193*t,.00116)for t in samples(0,1,32)],
                .00105,f.green2,6)
    for x in (-.011,.011):
        p.sweep([at(x,z,.0013)for z in samples(1.046,1.278,34)],.0012,f.green2,7)
    for i in range(5):
        x,y,z=at(.0,1.264-.047*i,.003)
        p.roll((x,y,z),(0,-1,0),[(0,.008),(.002,.0081),(.004,.0075)],f.gold,28,True)
        p.roll((x,y-.004,z),(0,-1,0),[(0,.0069),(.0017,.0066),(.0023,.004)],f.ivory,24,True)
        for s in (-1,1):
            p.roll((s*.00171,y-.0063,z),(0,-1,0),[(0,.00078),(.00037,.00073)],f.green,10,True)
    # Glazed pin badge conforms to the bust, with a raised rim and separate script.
    x0,z0=.094,1.267
    def plaque(u,v,offset):
        return at(x0+u,z0+v+.063*u,offset)
    for a,b,ofs,m in ((.036,.014,.0058,f.gold),(.0345,.0127,.0067,f.wine)):
        p.sheet(samples(-a,a,21),samples(-b,b,7),lambda u,v:plaque(u,v,ofs),(0,-1,0),m)
    typesetter(p)('Nora',.044,lambda u,v:plaque(u,v,.00763),f.ivory,True)
    assemble(f,p,'collar-and-name',lambda v:body.weights_at(v))

def make_skirt(f):
    p=Panel('Bottle-green sheath','sheath',.39)
    # Follow the upper thighs below the seat and blend into the pelvis at the side seams.
    def rig(v):
        t=(1-smooth(.581,.867,v.z))*.895
        k=smooth(-.095,.095,v.x)
        spine=.417*smooth(.94,1.104,v.z)
        return {'pelvis':1-t-spine,'thigh_l':k*t,'thigh_r':(1-k)*t,'spine_01':spine}
    p.sheet(arc(116),samples(.508,1.059,74),lambda a,z:skirt_point(a,z),(0,1,0),f.green,scale=(3.01,1.32))
    p.sheet(arc(112),[.509,.515,.521],lambda a,z:skirt_point(a,z,.0015),(0,1,0),f.green2)
    for h in (.511,.522):
        p.sweep([skirt_point(a,h,.002)for a in arc(125)],.00112,f.green2,6)
    for a in (-1.57,1.57,pi):
        p.sweep([skirt_point(a,z,.00127) for z in samples(.517,1.045,40)],.00131,f.green2,7)
    # Half apron in raised cotton, with gently scalloped corners and a stitched edge.
    def apron(u,t,offset=.009):
        angle=u*(.941+.069*t-.157*t**12)
        z=1.022-.385*t+.021*u*u*t+.021*t**9*abs(u)**5
        fullness=.005+.006*t+.006*sin(8*angle+t)**2+.003*t*cos(17*angle)
        return skirt_point(angle,z,offset+fullness)
    p.sheet(samples(-1,1,61),samples(0,1,38),apron,(0,-1,0),f.ivory,scale=(1.,1.36))
    for v in (.941,.956,.996):
        p.sweep([apron(t,v,.00997)for t in samples(-1,1,68)],.0017 if v<.98 else .0022,f.wine,8)
    for sign in (-1,1):
        p.sweep([apron(sign,t)for t in samples(0,1,52)],.0019,f.ivory,7)
    def pocket(u,v):
        return apron(.245+.557*u,.432+.301*v+.023*sin(pi*u),.013+.007*sin(pi*u)*(1-v)**2)
    p.sheet(samples(0,1,19),samples(0,1,11),pocket,(0,-1,0),f.ivory)
    p.sweep([pocket(u,.026)for u in samples(0,1,24)],.00147,f.wine,6)
    for a in (0.,1.):
        p.sweep([pocket(a,v)for v in samples(0,1,15)],.00093,f.thread,6)
    # Belt with a front buckle and tied ends at the back.
    p.sheet(arc(104),samples(1.002,1.06,10),lambda a,z:skirt_point(a,z,.015+.004*(1+cos(a))),
            (0,1,0),f.wine,scale=(3.1,.22))
    for z in (1.005,1.057):
        p.sweep([skirt_point(a,z,.016+.004*(1+cos(a))) for a in arc(106)],.00108,f.thread,5)
    p.sheet(arc(104),samples(0,1,8),lambda a,t:skirt_point(a,1.06+.002*sin(pi*t),
            (.015+.004*(1+cos(a)))*(1-t)-.006*t),(0,0,1),f.wine)
    path=[(-.034,1.008),(-.039,1.012),(-.039,1.049),(-.034,1.054),
          (.034,1.054),(.039,1.049),(.039,1.012),(.034,1.008),(-.034,1.008)]
    p.sweep([(x,-.169+.81*x*x,z)for x,z in path],.0032,f.gold,11)
    p.box((0,-.17,1.031),(.042,.003,.003),f.gold)
    for s in (-1,1):
        def ribbon(t,v):
            a=pi+s*(.035+.615*sin(t*pi)+.062*v*(2*t-1))
            z=1.032+(.009+.033*sin(pi*t))*v+.017*sin(t*pi)+.01*s*t
            return skirt_point(a,z,.023+.028*t+.013*sin(pi*t)+.007*cos(5*v))
        p.sheet(samples(0,1,21),samples(-1,1,7),ribbon,(0,1,0),f.wine)
        def tail(t,v):
            a=pi+s*(.085+.206*t+.116*v)
            z=1.035-t*(.139+.039*s)+.016*abs(v)*t
            return skirt_point(a,z,.018+.013*t+.005*sin(5*t+2*v))
        p.sheet(samples(0,1,24),samples(-1,1,7),tail,(0,1,0),f.wine)
    p.oval((0,.093,1.034),(.019,.023,.025),f.wine,12,24)
    assemble(f,p,'apron-and-dress',rig)

def scarf(f):
    p=Panel('Neck ribbon','silk',.15)
    def band(a,v):
        return (.064*cos(a)*(1+.053*v),-.031+.062*sin(a)-.006*v,
                  1.406+.022*sin(a)+.027*v+.002*sin(a*6+2*v))
    p.sheet(arc(64),samples(-1,1,9),band,(1,0,0),f.wine)
    for v in (-.87,.87):
        p.sweep([band(a,v)for a in arc(64)],.00145,f.ivory,6)
    p.oval((-.035,-.092,1.387),(.018,.016,.015),f.wine,12,24)
    for s in (-1,1):
        def silk(u,v):
            return (-.034-.07*u-.007*v,-.099-.014*sin(u*pi)-.007*v,
                    1.385+(.016+.022*u)*s+v*(.008+.009*u)-u*u*(.042-.012*s))
        p.sheet(samples(0,1,18),samples(-1,1,6),silk,(0,-1,0),f.wine)
        p.sweep([silk(t,.89)for t in samples(0,1,16)],.00114,f.ivory,6)
    assemble(f,p,'neckerchief',lambda v:{'spine_03':.68,'neck_01':.32})

def dress(f):
    f.green=textile(f,'juniper-poplin',(.087,.334,.304),391)
    f.green2=textile(f,'flat-felled-seam',(.088,.23,.205),131)
    f.ivory=textile(f,'buttercream-cotton',(.885,.823,.701),29)
    f.wine=textile(f,'garnet-silk',(.55,.112,.083),513,.431)
    f.gold=f.paint('Gold badge rail',(.773,.404,.116),.253)
    f.gold.node_tree.nodes['Principled BSDF'].inputs['Metallic'].default_value=.915
    f.thread=f.paint('Fine flax',(.497,.381,.246),.68)
    body=bodice(f)
    trim_front(f,body)
    make_skirt(f)
    scarf(f)
