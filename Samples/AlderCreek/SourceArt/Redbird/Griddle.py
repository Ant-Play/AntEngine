"""Short and tall stacks with a griddle crust, fresh berries and cutlery."""
from math import sin,cos,tau,pi,sqrt,exp
from random import Random
import numpy as np
from TownMaterials import png,tile_noise
from Surface import packed
from CoachSurface import arc,samples
from Panels import Panel
from Banquettes import TOP
from Buildings import prune,extend

def crust(f):
    n=1024
    rng=np.random.default_rng(4471)
    x,y=np.meshgrid(np.linspace(-1,1,n,dtype='f'),np.linspace(-1,1,n,dtype='f'))
    noise=lambda k:tile_noise(n,k,k,rng)
    s=noise(13);b=noise(28);g=noise(104);grit=noise(328)
    pinholes=np.clip((g+.36*grit-.519)*7.2,0,1)
    dark=.35+.16*s+.133*b+.178*g+.113*grit
    burn=np.clip(dark+.238*pinholes-.371*s*s+.174*np.cos(61*np.hypot(x,y)+b*11)*s,0,1)
    edge=np.clip((np.hypot(x,y)-.792-.093*s-.045*b)*5.3,0,1)
    color=np.array([.907,.622,.275])+burn[...,None]*np.array([-.432,-.413,-.217])
    color+=np.array([.154,.231,.203])*edge[...,None]
    h=.107*g+.054*b-.291*pinholes+.041*grit
    dx,dy=(np.roll(h,1,ax)-np.roll(h,-1,ax) for ax in (1,0))
    nm=np.dstack((dx,dy,np.ones_like(dx)))
    nm=.5+.5*nm/np.linalg.norm(nm,axis=-1,keepdims=True)
    orm=np.dstack((.969-.278*pinholes,.649+.18*g,np.zeros_like(b)))
    files=f.paths('griddle-crust')
    for path,pix in zip(files,(color,nm,orm)):png(path,packed(pix))
    return f.textured('Buckwheat cakes',files)

def cake(p,f,seed,z):
    x=.0056*sin(9*seed);y=.003*cos(11*seed)
    sides=104
    rows=[]
    for r,h in ((.076,.0),(.094,.002),(.104,.004),(.107,.008),(.108,.015),
            (.104,.021),(.097,.023),(.087,.024),(.066,.0235),(.045,.024),(.017,.0245)):
        row=[]
        for a in arc(sides)[:-1]:
            w=seed*.31+a
            radius=r*(1+.026*sin(w*3)+.021*cos(a*5+seed)+.013*sin(w*11)+.006*sin(w*26))
            ripple=.00117*sin(7*a+seed)*cos(a*3)+.0009*sin(19*w)+.00051*cos(29*w)
            row.append((x+radius*cos(a),y+radius*sin(a),z+h+ripple*r/.108))
        rows.append(row)
    p.skin(rows,f.cake,repeat=.225,project=True,shift=(.5,.5))
    # Local glaze follows the irregular top, with isolated drips at the margin.
    return x,y

def cloth(p,f,side):
    # Fold around the selvedge. The hem, both stripes and fork share a local datum.
    def flap(u,v,d=0):
        return (.145*u,.238*side+.044*v,
            .0044+.00067*sin(2*v+u*11)+.00025*sin(70*u)+.00157*(abs(v)**6+u**16)+d)
    for z in (.0,-.002):
        p.sheet(samples(-1,1,35),samples(-1,1,10),lambda a,b:flap(a,b,z),(0,0,1),f.ceramic)
    for x in (-.829,-.757):
        p.sheet([x,x+.041],samples(-1,1,10),lambda a,b:flap(a,b,.00064),(0,0,1),f.enamel)
    k=len(p.vertices)
    for s in (-1,1):
        path=[(-.108,.001,.012),(-.103,.008,.012),(-.092,.011,.012),(-.069,.01,.011),
            (.007,.005,.01),(.037,.005,.014),(.052,.008,.018),(.059,.012,.016)]
        for x,r,z in path:
            p.vertices.extend((x,r*b,z+.001*s-.0017*b*b) for b in samples(-1,1,8))
        first=len(p.vertices)-len(path)*9
        for i in range(len(path)-1):
            for j in range(8):
                a=first+i*9+j;p.face((a,a+9,a+10,a+1)[::s],f.chrome,True)
    p.sweep([(-.097,.0,.0136),(-.078,0,.0135),(-.032,0,.0121)],.00071,f.brass,6)
    if side>0:
        p.box((.063,0,.015),(.013,.026,.0021),f.chrome)
        for j in range(4):
            y=(j-1.5)*.0074
            p.sweep([(.064,y,.016),(.072,y,.012),(.084,y,.01),
                    (.103,y,.012),(.114,y,.016)],.00165,f.chrome,7)
    else:
        for k1 in (-1,1):
            p.sheet(arc(42),samples(.008,1,9),lambda a,t:(.092+.037*t*cos(a),
                .021*t*sin(a),.0084+.0092*t*t+.0007*k1),(0,0,k1),f.chrome)
    p.pose(k,0,.238*side,0,.041*side)

def stack(p,f,n):
    p.turned((0,0,0),[(.063,0),(.081,0),(.081,.004),(.105,.006),(.127,.009),
         (.151,.019),(.166,.023),(.17,.025),(.17,.028),(.166,.03),(.153,.026),(.122,.014),
         (.117,.013),(.108,.012),(.047,.011)],f.ceramic,86)
    for r,h in ((.162,.029),(.155,.027),(.122,.015)):
        p.sweep([(r*cos(t),r*sin(t),h) for t in arc(88)],.00117,f.green,6)
    for i in range(n):
        cx,cy=cake(p,f,i+n,.011+i*.023)
    z=.013+n*.023
    p.press([(z,.006,-.001,.023,.021,.006),(z+.008,.007,-.001,.024,.021,.007),
             (z+.013,.008,0,.022,.02,.007),(z+.015,.009,0,.019,.017,.008)],f.butter)
    for j in (0,1):
        a=-.386+2.02*j+n*.467
        x=cos(a);y=sin(a)
        flow=[(.022,z+.001),(.054,z+.0017),(.093,z+.002),(.105,z-.002),(.109,z-.012)]
        for k in range(n):
            if k:flow.append((.106,z-k*.023-.004))
            flow.append((.11,max(.015,z-(k+1)*.023)))
        p.sweep([(cx+x*r,cy+y*r+.004*sin(91*h),h)for r,h in flow],.0043,f.maple,11)
        p.oval((.126*x,.126*y,.015),(.021,.015,.0034),f.maple,9,17)
    rng=Random(n*107)
    for j in range(12):
        a=.062+j*.423+.33*n
        r=.067+rng.uniform(-.018,.011) if j<9 else .129
        x=r*cos(a);y=r*sin(a);h=(z if j<9 else .017)+.012
        if j%3:
            p.oval((x,y,h),(.0124,.012,.0121),f.blue,10,19)
            for b in arc(5)[:-1]:
                p.oval((x+.003*cos(b),y+.003*sin(b),h+.011),(.0016,.0016,.0018),f.bloom,4,7)
        else:
            # Raspberries: the drupelets catch separate highlights.
            for k in range(53):
                c=(k/53)*1.88-.762;t=k*2.4
                radius=.0114*cos(c)
                p.oval((x+radius*cos(t),y+radius*sin(t),h+.017*sin(c)),(.00399,.004,.004),f.ruby,5,7)
    for s in (-1,1):cloth(p,f,s)

def serve(o,f):
    ob=o['harvest.cafe.settings']
    if not prune(ob,lambda mat,lo,hi:-3.213<lo.x and hi.x<-2.6 and hi.z<1.144 or hi.x<-4):
        raise ValueError('No plates to replace')
    f.butter=f.plain('Cultured butter',(.939,.686,.281),.392)
    f.maple=f.plain('Maple concentrate',(.197,.046,.008),.164)
    f.blue=f.plain('Highbush berries',(.034,.038,.084),.405)
    f.bloom=f.plain('Berry bloom',(.117,.141,.206),.687)
    f.ruby=f.plain('Ripe raspberry',(.369,.013,.009),.392)
    f.cake=crust(f)
    p=Panel('Short and tall stacks','stacks',.25)
    for y,n in ((1.6,2),(6.6,4)):
        k=len(p.vertices);stack(p,f,n);p.pose(k,-2.943,y,TOP,.061*(n-3))
    for i,y in enumerate((1.6,4.1,6.6)):
        k=len(p.vertices)
        bouquet(p,f,i)
        p.pose(k,-4.259,y-.14,TOP,.39*i)
    extend(ob,p)
    return ['harvest.cafe.settings']

def bouquet(p,f,group):
    # Three different arrangements of double zinnias. Bend each stem into the
    # neck of the fluted bud vase, cup the petal edges, and stagger the whorls.
    rng=Random(3901+group)
    foliage=f.palette.plain('Zinnia foliage',(.052,.092,.017),.586,double=True)
    foliage['antDiffuseWrap']=.16
    gold=f.plain('Zinnia pollen',(.635,.277,.014),.66)
    flowers=[f.palette.plain('Zinnia petal '+str(j),col,.524,double=True)
             for j,col in enumerate([(.644,.058,.019),(.813,.341,.033),(.926,.638,.291),(.561,.046,.029)])]
    for m in flowers:m['antDiffuseWrap']=.162
    p.turned((0,0,0),[(.047,0),(.06,.005),(.061,.009),(.051,.017),(.056,.022),
        (.073,.052),(.074,.075),(.069,.099),(.058,.119),(.039,.144),(.029,.171),
        (.03,.194),(.037,.206),(.035,.213),(.03,.215),(.025,.21),(.023,.194),(.021,.175)],f.jade,47)
    for j in range(22):
        a=j*tau/22
        p.sweep([(r*cos(a),r*sin(a),z)for r,z in ((.051,.018),(.055,.025),
            (.07,.048),(.074,.069),(.07,.094),(.058,.118),(.035,.151))],.0023,f.green,6)
    for z,r in ((.01,.06),(.162,.032),(.204,.036)):
        p.sweep([(r*cos(t),r*sin(t),z)for t in arc(39)],.0019,f.brass,7)
    for j in range(6):
        a=2.398*j+.67*group
        tx=(.098 if j else .021)*cos(a);ty=(.073 if j else .004)*sin(a)
        z=.411-.024*j+rng.uniform(-.012,.014)
        def stem(t):
            return (tx*(.111+.889*t**1.28),ty*(.111+.889*t**1.12),.181+(z-.181)*t)
        p.sweep([stem(t)for t in samples(0,1,13)],.0028,foliage,7)
        for k in range(3):
            x0,y0,z0=stem(.221+k*.189)
            b=a+(-1)**k*.973+.28*k
            def leaf(t,v):
                u=.088*t
                w=v*.016*sin(pi*t)**.632+.004*sin(5*t)
                return (x0+u*cos(b)-w*sin(b),y0+u*sin(b)+w*cos(b),
                        z0+.074*t-.064*t*t+.013*v*v*sin(pi*t))
            p.sheet(samples(.008,.993,11),[-1,-.65,0,.65,1],leaf,(0,0,1),foliage)
        p.oval((tx,ty,z),(.012,.012,.009),gold,7,13)
        for layer in range(3):
            for k in range(17-layer*3):
                b=k*tau/(17-layer*3)+a+layer*.31
                length=rng.uniform(.039,.052)-.0094*layer
                width=rng.uniform(.006,.012)*(1-.12*layer)
                offset=rng.uniform(-.004,.005)+.005*layer
                def petal(t,v):
                    r=.004+length*t
                    w=v*width*sin(t*pi*.85)**.58
                    h=(.005*sin(t*pi)+offset*t+.0065*v*v*t+.003*layer-.003*t**5)
                    return (tx+r*cos(b)-w*sin(b),ty+r*sin(b)+w*cos(b),
                            z+h-.46*r*cos(b-a)+.002*v*t)
                p.sheet(samples(.011,.991,6),[-1,-.4,0,.4,1],petal,(0,0,1),flowers[(group+j+int(layer==2))%4])
        for k in range(19):
            b=tau*k/19
            p.oval((tx+.009*sin(b),ty+.009*cos(b),z+.008),(.0017,.0017,.0031),gold,4,6)
