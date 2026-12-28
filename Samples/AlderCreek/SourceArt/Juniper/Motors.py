"""Original vehicles at the other four parking spaces on Main Street."""
from math import sin,cos,pi,tau
from types import SimpleNamespace
import random,bpy
from CoachSurface import Shell,samples,arc,grain
from CoachPanels import flank
from RunningGear import TRACK,AXLES,Z
from RoadProfile import road_z
from MotorCourt import PARKING
from Coupe import typesetter
from Buildings import extend


def paint(pal):
    f=SimpleNamespace()
    materials=bpy.data.materials
    f.gold=materials['Warmed brass script']
    f.dark=materials['Dashboard satin black']
    f.steel=materials['Hub steel']
    f.chrome=materials['Vehicle nickel']
    f.rubber=materials['Vulcanized sidewalls']
    f.cream=materials['Wheat bolsters']
    f.leather=materials['Chestnut upholstery']
    f.ivory=pal.plain('Delivery van cream lettering',(.776,.657,.41),.434,.085,double=True)
    f.ink=pal.plain('Faded print on craft paper',(.044,.032,.017),.737,double=True)
    f.blue=pal.plain('Fountain pen blue',(.022,.095,.129),.712,double=True)
    f.stamp=pal.plain('Raised sidewall casting',(.054,.047,.042),.608,double=True)
    f.wood=materials['Salvaged fir']
    f.leaf=pal.plain('Orchard foliage cuttings',(.087,.149,.029),.565,double=True)
    f.tie=pal.plain('Truck bed manila cord',(.416,.261,.114),.884)
    f.rust=pal.plain('Hot rolled cargo fittings',(.164,.071,.026),.674,.403)
    f.fruit=[pal.plain('Cider apple '+str(i),c,.31)for i,c in enumerate(
            [(.483,.023,.012),(.683,.063,.009),(.686,.295,.012),(.321,.41,.025)])]
    for i,m in enumerate(f.fruit):
        bs=m.node_tree.nodes['Principled BSDF']
        bs.inputs['Coat Weight'].default_value=.265;bs.inputs['Coat Roughness'].default_value=.29
    f.worn=pal.plain('Scuffed tin',(.246,.274,.27),.46,.682)
    grain(f.worn,pal,'tinplate',.433,.272)
    return f


def bed(p,f,mark,who,rng):
    market=who=='harbor'
    # Stake pockets, through-bolts and slatted, hand-painted rack.
    for side in (-1,1):
        for i in range(3):
            x=-2.191+i*.757
            p.box((x,side*.729,1.218),(.083,.056,.382),f.wood)
            p.box((x,side*.729,1.097),(.099,.061,.056),f.rust)
            p.box((x,side*.729,1.4),(.093,.066,.029),f.worn)
            for z in (1.181,1.326):
                p.roll((x,side*.785,z),(0,side,0),[(0,.018),(.004,.018),(.004,.013)],f.worn,14,True)
                p.roll((x,side*.789,z),(0,side,0),[(0,.009),(.008,.009)],f.rust,6,True)
        for z in (1.181,1.326):
            p.box((-1.426,side*.771,z),(1.674,.027,.137),f.wood)
        p.box((-1.425,side*.79,1.255),(1.273,.024,.264),f.blue if market else f.ink)
        for z in (1.137,1.371):p.box((-1.425,side*.805,z),(1.223,.003,.004),f.ivory)
        for word,h,w,script in ([('Cedar Falls',1.294,.539,True),('VALLEY   ORCHARDS     -     SINCE  1936',1.183,.736,False)]
                  if market else [('Redbird',1.291,.448,True),('COFFEE    AND    HOMEMADE  PIE',1.183,.691,False)]):
            mark(word,w,lambda u,v:(-1.425-side*u,side*.806,h+v),f.ivory,script)
        for j in range(27):
            p.box((-1.425+rng.uniform(-.57,.57),side*.803,rng.choice([1.128,1.381])+rng.uniform(-.003,.003)),
                (rng.uniform(.003,.048),.003,rng.uniform(.001,.006)),f.wood)
    for edge in (-1,1):
        y=edge*.542
        p.roll((-2.334,y,.631),(0,1,0),[(-.124,.019),(.128,.019)],f.steel,16,True)
        for j in (-1,1):
            p.box((-2.348,y+j*.081,.685),(.018,.045,.13),f.worn)
            p.roll((-2.358,y+j*.081,.714),(-1,0,0),[(0,.008),(.005,.008)],f.rust,6,True)
        # Individual oblong links on the tailgate retaining chain.
        for j in range(12):
            t=j/11
            a=-2.286+.273*t
            b=edge*.718
            h=1.078-.084*sin(pi*t)
            p.hose([(a+.019*cos(q),b+(.0077*sin(q) if j%2 else 0),
                h+(-.017*cos(pi*t)*cos(q))+(0 if j%2 else .009*sin(q)))for q in arc(15)],.00258,f.worn,6)
    # The raised tailgate stamping follows the metal, with nickel strike plates.
    for z in (.689,1.013):
        p.box((-2.341,0,z),(.012,1.301,.016),f.chrome)
    mark('CANYON',.765,lambda u,v:(-2.342,-u,.879+v),f.chrome)
    for side in (-1,1):
        for j in range(4):
            p.box((-2.343,side*(.449+.051*j),.865),(.012,.024,.142),f.worn)
    for k in range(4):
        x=-2.03+.398*k
        for sign in (-1,1):
            y=.347*sign
            if market:crate(p,f,rng,x,y, .661, k%2 and sign>0)
            else:cans(p,f,x,y,k,sign)
    for x in (-1.834,-1.036):
        y=.699
        path=[(x,-.788,1.152),(x,-.801,1.392),(x,-.768,1.407),(x,-y,1.401),
              (x+.01,0,1.379),(x,y,1.401),(x,.768,1.407),(x,.801,1.392),(x,.794,1.132)]
        p.hose(path,.0087,f.tie,9)
        for side in (-1,1):
            p.hose([(x+.017*cos(v),side*(.776+.015*sin(v)),1.116+.0024*v) for v in samples(0,tau*4,52)],.0047,f.tie,6)


def crate(p,f,rng,x,y,z,loaded):
    for i in range(5):
        p.box((x,y+(i-2)*.12,z+.019),(.382,.114,.038),f.wood)
    for s in (-1,1):
        for e in (-1,1):
            p.box((x+.155*s,y+.274*e,z+.284),(.044,.041,.555),f.wood)
        for k in range(6):
            h=z+.078+k*.089
            p.box((x+.181*s,y,h),(.018,.624,.067),f.wood)
            p.box((x,y+.303*s,h),(.351,.018,.068),f.wood)
            for e in (-1,1):
                p.roll((x+.155*e,y+.307*s,h),(0,s,0),[(0,.004),(.007,.0038)],f.rust,6,True)
    if not loaded:
        for j in range(4):p.box((x+(j-1.5)*.089,y,z+.564),(.086,.604,.023),f.wood)
        return
    # Fruit visible between slats and above the rim, with stem pits and leaves.
    for j in range(3):
        for i in range(5):
            u=x+(j-1)*.099+rng.uniform(-.01,.01)
            v=y+(i-2)*.104+rng.uniform(-.009,.009)
            h=z+.524+rng.uniform(-.013,.016)
            mat=rng.choice(f.fruit)
            p.turned((u,v,h),[(.003,-.036),(.021,-.04),(.034,-.033),(.047,-.012),
                (.05,.008),(.045,.031),(.033,.046),(.02,.044),(.008,.036),(.003,.029)],mat,21)
            p.tube([(u,v,h+.029),(u+.007,v+.004,h+.066)],.0025,f.wood,7)
            if (i+j)%3==0:
                p.sheet(samples(0,1,9),[-1,0,1],lambda a,b:(u+.006+.062*a,v+.014*b*sin(pi*a),
                    h+.062+.009*sin(4*a)+.004*abs(b)),(0,0,1),f.leaf)


def cans(p,f,x,y,k,sign):
    z=.658
    for dj in (-1,1):
        v=y+.153*dj
        h=.526 if (k+int(dj>0)+int(sign>0))%3 else .667
        p.turned((x,v,z),[(.129,0),(.134,.007),(.134,.029),(.125,.037),(.125,h-.117),
            (.124,h-.108),(.092,h-.061),(.088,h-.046),(.089,h-.03),(.104,h-.027),
            (.104,h-.018),(.091,h-.015),(.09,h)],f.worn,31)
        for t in (h-.141,h-.125,h-.031):
            p.turned((x,v,z+t),[(.13 if t<h-.1 else .096,0),(.128 if t<h-.1 else .096,.007)],f.steel,26)
        p.hose([(x+a,v,z+h+b)for a,b in [(-.042,0),(-.038,.026),(.038,.026),(.042,0)]],.006,f.rust,8)
        for side in (-1,1):
            p.hose([(x+side*u,v+.035*sin(a),z+h-.136+.036*cos(a))
                 for a,u in [(q,.124+.017*sin(q))for q in samples(0,tau,18)]],.005,f.worn,6)


def trim(p,f,mark,name,truck):
    rng=random.Random(97+len(name))
    for side in (-1,1):
        # Stamped sidewall and recessed valve, safely above the contact patch.
        for i,axle in enumerate(AXLES):
            cy=side*(TRACK+.112)
            for a,word in ((pi/2,'WESTERN   RADIAL'),(pi*1.5,'P215 / 70   R 15')):
                def wrap(u,v):
                    t=a+side*u/.29
                    r=.288+v*(1 if a<pi else -1)
                    return (axle+r*cos(t),cy-side*.0008*(r-.29),Z+r*sin(t))
                if a>pi:
                    def place(u,v):return wrap(-u,v)
                else:place=wrap
                mark(word,.342,place,f.stamp)
            turn=1.98+i*1.21+side*.45
            x=axle+.193*cos(turn);z=Z+.193*sin(turn)
            p.roll((x,side*.901,z),(0,side,0),[(0,.007),(.023,.006),(.035,.005)],f.rubber,13,True)
            p.roll((x,side*.935,z),(0,side,0),[(-.004,.006),(.005,.006)],f.gold,7,True)
        # Small badge, lower rocker weather strip and fasteners formed on the curved door.
        label={'harbor':'ORCHARD CO.','delivery':'REDBIRD','merlot':'Caldera','butter':'Solana'}[name]
        cx=.262 if truck else .338
        def place(u,h):
            x,z=cx-side*u,(.576 if truck else .849)+h
            return (x,side*(flank(x,z)+.0028),z)
        mark(label,.646 if truck else .296,place,f.ivory if truck else f.chrome,not truck)
        if truck:
            mark('ALDER CREEK     -     CALIFORNIA',.549,lambda a,b:place(a,b-.114),f.ivory)
            for s in (-1,1):
                p.hose([place(u,s*.07+.015)for u in samples(-.392,.392,52)],.0028,f.gold,8)
        for level,mat in ((.273,f.steel),(.285,f.chrome)):
            p.hose([(x,side*(flank(x,level)+.005),level)for x in samples(-.905,.927,57)],.0056,mat,10)
        for j in range(14):
            x=rng.uniform(-.896,.894)
            z=rng.uniform(.28,.364)
            p.hose([(x+t,side*(flank(x+t,z)+.0023),z+.0014*sin(121*t+x)) for t in samples(0,.017+.047*rng.random(),6)],
                    rng.uniform(.00036,.00137),f.rust if truck else f.steel,5)
    # Rear-view mirror and double sun visors. Keep the view through the front clear.
    roof=1.483 if truck else 1.379
    p.hose([(.417,0,roof+.035),(.401,0,roof-.014),(.341,0,roof-.058)],.011,f.chrome)
    p.oval((.341,0,roof-.073),(.025,.138,.042),f.dark,12,34)
    p.oval((.328,0,roof-.073),(.013,.132,.037),f.chrome,14,34)
    for side in (-1,1):
        p.oval((.321,side*.361,roof-.009),(.091,.183,.023),f.cream,10,26)
    # Radio dial and knobs on the actual fascia. A road atlas on the passenger side.
    p.box((.494,-.366,.867),(.027,.281,.123),f.chrome)
    p.box((.476,-.366,.884),(.014,.253,.048),f.dark)
    for i in range(31):
        p.box((.468,-.468+.0068*i,.893),(.003,.0018,.022 if i%5==0 else .011),f.ivory)
    for j in range(6):
        p.box((.463,-.456+.036*j,.837),(.047,.029,.016),f.cream)
    for k in (-1,1):
        p.roll((.482,-.366+.182*k,.866),(-1,0,0),[(0,.027),(.041,.027),(.042,.024)],f.chrome,24,True)
    if not truck:
        p.box((.661,-.408,1.019),(.204,.283,.012),f.ink)
        for i in range(4):
            p.box((.658,-.409,1.029+.002*i),(.199,.277,.003),f.ivory)
        for j in range(3):
            p.hose([(.592+.051*j+.013*sin(t*7+j),-.53+.25*t,1.039)for t in samples(0,1,23)],.0017,f.blue,5)
        mark('SIERRA',.085,lambda u,v:(.594+v,-.414-u,1.040),f.ink)
    else:bed(p,f,mark,name,rng)


def build(group,export,objects,pal,work):
    if group!='MainStreet':return
    f=paint(pal)
    for name,x,y,d,_,truck in PARKING:
        if name=='pear':continue
        p=Shell(name+' wagon fittings','work.vehicles',.356)
        trim(p,f,typesetter(p),name,truck)
        l,r=road_z(y-TRACK),road_z(y+TRACK)
        slope=(r-l)/(2*TRACK)
        p.vertices=[(x+d*u,y+d*v,(l+r)*.5-.008+z+slope*d*v) for u,v,z in p.vertices]
        clearance=min(z-road_z(v)for u,v,z in p.vertices if -9.9<=v<=-3)
        if clearance<.025:raise ValueError((name,'auxiliary geometry too low',clearance))
        extend(objects['street.auto.'+name],p)

