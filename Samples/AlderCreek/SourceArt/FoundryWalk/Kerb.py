"""Street poles, framed cedar boxes, plants and the drainage edge."""
from math import cos,sin,tau,pi
from random import Random
import bpy
from RoadProfile import road_z
from Flowering import fill


def blade(k,p,i,x,y):
    m=bpy.data.materials
    iron,brass=m['Street lamp painted iron'],m['Street lamp rim bronze']
    start=len(p.vertices)
    side=-1 if i in (1,2) else 1
    for z in (2.133,3.238):
        p.turned((0,0,z),[(.094,-.047),(.108,-.039),(.108,.037),(.092,.055)],iron,28)
        p.turned((0,0,z),[(.107,-.028),(.111,-.027),(.111,-.019),(.107,-.017)],brass,28)
        p.roll((0,0,z),(side,0,0),[(.088,.034),(.126,.035),(.146,.016),(.718,.016),
                                       (.733,.029),(.759,.025),(.777,.006)],brass,20,True)
        for a in (.172,.674):
            p.roll((side*a,0,z),(side,0,0),[(-.009,.023),(.009,.023)],iron,12,True)
            p.sweep([(side*a,0,z),(side*a,.009,z+.044*(1 if z<3 else -1))],.006,iron,8)
    w,h=.496,1.052
    def point(u,v,f):
        wave=sin(pi*v)*(.031+.038*sin(5.1*u+2*v+i))+.008*sin(13*u+7*v)*sin(pi*v)
        return side*.433+(u-.5)*w,-.0027*f+wave,2.158+v*h-.017*sin(pi*u)*sin(pi*v)
    # The mounting rails stay fixed. The two printed faces read in the same
    # direction when approaching from opposite sidewalks.
    for face in (1,-1):
        for a in range(18):
            for b in range(23):
                def st(u,v):return ((a+u)/18,(b+v)/23)
                q=[st(0,0),st(1,0),st(1,1),st(0,1)][::face]
                uv=[((512*(i%4)+7+498*(u if face>0 else 1-u))/2048,1-(1145-1138*v)/2048) for u,v in q]
                p.panel([point(u,v,face) for u,v in q],k.ink,uv)
    for a in (0,1):
        p.sweep([point(a,b/23,0) for b in range(24)],.004,brass,7)
        p.sweep([point(b/18,a,0) for b in range(19)],.006,iron,7)
    # The existing hanging baskets have 274 mm rims centred 523 mm off-axis.
    # Turn the banner down the street and maintain clearance on both sides.
    angle=1.271
    if .523*sin(angle) < .274+.080+.12:raise ValueError('Bracket clearance')
    p.pose(start,x,y,0,side*angle)
    # Painted access panel and a boot collar on the original lamp post.
    for r,z,h in ((.284,.086,.018),(.188,.423,.026),(.118,.583,.032),(.106,1.063,.059)):
        p.turned((x,y,z),[(r,-.011),(r+.006,0),(r+.006,h),(r-.009,h+.011)],brass,32)
    for n in range(12):
        t=n*tau/12
        p.sweep([(x+cos(t)*r,y+sin(t)*r,z) for z,r in ((.125,.258),(.232,.213),(.427,.167))],.009,iron,9)
    p.box((x,y-.089,.779),(.096,.028,.251),iron)
    k.trim(p,x,y-.106,.779,.089,.241,.019,brass,.004)
    for t in (-1,1):k.button(p,x,y-.106,.779+t*.089,.006)


def greenery(p,x,y,s,rng):
    # Stems descend past the rim. Elliptic leaves have a folded centre and
    # the petal whorls are curved away from the disk, not crossed cards.
    m=bpy.data.materials
    leaf=m['Planter waxed leaves']
    young=m['Planter young leaves']
    core=m['Planter flower centers']
    flower=rng.choice([m['Planter nasturtium '+tag] for tag in ('apricot','cream','pink','orange')])
    span=rng.uniform(.103,.307)
    turn=rng.uniform(-.108,.104)
    roots=[(x+.068*sin(pi*u+.769)*u+turn*u,y+s*(.069+.218*sin(pi*.53*u)),.502+.579*u-(.536+span)*u*u)
           for u in [i/12 for i in range(13)]]
    p.sweep(roots,.0034,leaf,6)
    for i in range(4,13):
        a,b,h=roots[i]
        t=.93*i
        r=rng.uniform(.029,.054)
        def loc(u,v):
            return (a+r*(u*cos(t)-v*sin(t)),b+r*(u*sin(t)+v*cos(t)),h+r*(.37*u-.53*u*u+.48*abs(v)))
        for e in (-1,1):
            for j in range(6):
                u=j/6
                v=(j+1)/6
                coords=[loc(u,0),loc(v,0),loc(v,e*(.031+.492*sin(v*pi))),loc(u,e*(.031+.492*sin(u*pi)))][::e]
                p.panel(coords,young if i>9 else leaf)
    if rng.random()<.48:return
    a,b,h=roots[rng.choice((5,6,7,8))]
    b+=s*.042
    p.sweep([roots[4],(a,b,h+.018)],.003,leaf,6)
    for j in range(7):
        t=tau*j/7
        def loc(u,v):
            return (a+u*cos(t)-v*sin(t),b+s*(.39*u+.096*v),h+.018+u*sin(t)+v*cos(t))
        p.panel([loc(.004,-.005),loc(.031,-.013),loc(.041,-.008),loc(.042,.006),loc(.033,.014),loc(.004,.006)][::s],flower)
    p.roll((a,b,h+.018),(0,s,0),[(0,.014),(.012,.012),(.017,.004)],core,11,True)


def beds(k):
    rng=Random(747)
    m=bpy.data.materials
    steel=m['Street lamp painted iron']
    timber=m['Planter honey cedar']
    for i,(x,y,w) in enumerate(((-6.54,-.61,1.36),(6.46,-.68,1.36),(10.10,-.38,1.64),
                                  (-7.29,-11.08,1.36),(18.9,-2.32,1.36))):
        p=k.panel('Cedar returns')
        for side in (-1,1):
            k.sill(p,x,y+.296*side,.559,w+.043,.074,.032,timber)
            k.sill(p,x+(w/2-.027)*side,y,.558,.074,.54,.03,timber)
            a=x+side*(w/2-.055)
            for s in (-1,1):
                p.box((a,y+.303*s,.304),(.061,.019,.474),steel)
                for h in (.135,.331,.493):
                    k.button(p,a,y+.313*s,h,.008,s)
            k.sill(p,a,y,.057,.151,.598,.062,steel)
        k.finish(f'district.street.flowerbox.{i:02}.box',p)
        p=k.panel('Hanging nasturtiums')
        fill(p,x,y,w,rng)
        for j in range(13):
            greenery(p,x+(.5-(j+.5)/13)*(w-.159)+rng.uniform(-.033,.033),
                     y+(-.077 if i!=3 else .077),1 if i==3 else -1,rng)
        k.finish(f'district.street.flowerbox.{i:02}.blooms',p,replace=True)


def gutter(k):
    m=bpy.data.materials
    pebble=[m['Curb sand concrete'],m['Curb recess and repair'],m['Planter dark soil']]
    wet=k.paint('damp basalt',(.043,.035,.029),.237,.028)
    wet['antClearcoat']=.23
    rng=Random(982)
    for n,x in enumerate((-16.4,-2.8,11.3,23.5)):
        p=k.panel('Washed grit',.359)
        for s in (-1,1):
            length=rng.uniform(.372,.82)
            profile=[]
            for i in range(37):
                t=i/36
                a=x+s*(.362+length*t)
                width=(1-t)*(.073+.041*cos(10*t)+rng.uniform(.021,.076))+.005
                profile.append([(a,b,road_z(b)+.00204) for b in (-3.016-width,-3.015)])
                if i:
                    q=[profile[i-1][0],profile[i][0],profile[i][1],profile[i-1][1]][::s]
                    p.panel(q,wet,[(u/.73,v/.73) for u,v,_ in q])
            for j in range(117):
                a=x+s*(.405+rng.random()**2*1.04)
                b=-3.056-.231*rng.random()**3
                r=rng.uniform(.0026,.012)
                p.turned((a,b,road_z(b)+.001),[(r,-.001),(r,.24*r),(.58*r,.67*r)],rng.choice(pebble),5)
        k.finish(f'district.street.stormdrain.{n:02}',p)


def build(k):
    k.printed('district')
    for i,x in enumerate((-18.4,-7.9,7.48,19.9,29.4)):
        p=k.panel('Pole banner')
        blade(k,p,i,x,-2.30)
        k.finish(f'district.street.lamp.{i:02}',p)
    for name,tint in (('waxed leaves',(.042,.121,.038)),('young leaves',(.089,.213,.067)),
                      ('nasturtium cream',(.824,.587,.253)),('nasturtium pink',(.539,.084,.119))):
        m=bpy.data.materials['Planter '+name]
        m.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value=(*tint,1)
        m.diffuse_color=(*tint,1)
    beds(k)
    gutter(k)
    p=k.panel('Wayfinding')
    for h in (1.561,1.892,2.538):
        p.turned((8.01,-1.17,h),[(.068,-.041),(.085,-.026),(.086,.006),(.078,.021),(.067,.035)],k.brass,22)
    p.turned((8.01,-1.17,2.568),[(.055,0),(.08,.022),(.073,.059),(.049,.082),(.012,.102)],k.green,26)
    p.box((8.01,-1.241,1.729),(.41,.044,.308),k.dark)
    k.sign(p,(1536,1664,512,384),8.01,-1.266,1.729,.392,.291)
    k.trim(p,8.01,-1.27,1.729,.409,.301,.018,k.brass,.005)
    k.finish('district.street.wayfinding',p)
