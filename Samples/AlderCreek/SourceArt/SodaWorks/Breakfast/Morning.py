"""Breakfast service. Layout in metres in the original room coordinates."""
import math
from math import sin,cos,pi,tau,sqrt
from random import Random
import bpy
from Buildings import extend
from Panels import Panel
from CoachSurface import arc,samples
from Coupe import typesetter
from Paper import Press
from Prep import station
from Fountain import shake,cloche,flint
from Linen import towel
from Patina import enamel,cushion


def grinder(p,f):
    # Doser, neck, transparent hopper and a fork to support an empty portafilter.
    base=len(p.vertices)
    red=bpy.data.materials['Soda Claret porcelain']
    p.press([(0,0,0,.144,.093,.034),(.009,0,0,.146,.095,.035)],f.black)
    p.press([(.009,0,0,.145,.094,.035),(.022,0,0,.142,.091,.034),
             (.028,0,0,.136,.087,.031)],f.steel)
    p.press([(.026,.046,0,.081,.084,.027),(.03,.046,0,.081,.084,.027),
             (.068,.049,0,.077,.079,.027),(.206,.05,0,.068,.073,.028),
             (.264,.05,0,.075,.079,.026),(.282,.05,0,.072,.074,.026)],red)
    for j in range(12):
        p.sweep([(.014+.008*j,-.077,.053),(.015+.008*j,-.073,.14)],.0018,f.ink,6)
    p.turned((.036,0,.279),[(.087,0),(.087,.012),(.082,.014),(.082,.034),
             (.079,.036),(.066,.037),(.063,.042),(.056,.063)],f.black,42)
    for j in range(34):
        a=tau*j/34
        p.sweep([(.036+.082*cos(a),.082*sin(a),.293),(.036+.082*cos(a),.082*sin(a),.31)],
                .0022,f.chrome,5)
    p.turned((.036,0,.331),[(.051,0),(.054,.012),(.09,.087),(.094,.185),
             (.092,.189)],flint(f),48)
    p.turned((.036,0,.515),[(.096,0),(.097,.005),(.093,.012),(.077,.017),(.016,.024)],f.black,48)
    bean=f.plain('Coffee bean roast',(.062,.023,.009),.362)
    dark=f.plain('Drum roast',(.027,.012,.007),.403)
    p.turned((.036,0,.335),[(.042,0),(.076,.082),(.079,.115),(.065,.118)],dark,36)
    rng=Random(48)
    for j in range(188):
        a=j*2.39996
        h=.122*(j/188)**.51
        r=min(.082,.046+h*.41)
        if j>147:
            r=rng.uniform(.012,.081)
            h=.121+rng.uniform(-.004,.003)
        p.oval((.036+r*cos(a),r*sin(a),.335+h),(.0063,.0049,.0043),
               bean if j%4 else dark,4,7)
    p.turned((-.058,0,.132),[(.037,0),(.051,.017),(.054,.023),(.054,.097),
             (.047,.104)],f.steel,40)
    p.turned((-.058,0,.182),[(.055,0),(.055,.016)],f.black,36)
    p.sweep([(-.058,-.046,.184),(-.081,-.072,.177),(-.116,-.081,.156)],.004,f.chrome)
    p.sweep([(-.103,-.077,.164),(-.143,-.088,.143)],.009,f.black)
    for sign in (-1,1):
        p.sweep([(-.016,sign*.024,.087),(-.098,sign*.024,.087),(-.104,sign*.024,.096)],.005,f.chrome)
    p.roll((-.015,0,.053),(-1,0,0),[(0,.021),(.022,.021),(.023,.017)],f.black,24,True)
    p.pose(base,4.724,4.785,1.,.071)


def cabling(p,f):
    # The kettle and mixer are connected to separate grommets at the rear of the slab.
    p.sweep([(3.55,4.164,1.139),(3.615,4.163,1.124),(3.641,4.167,1.121),
             (3.692,4.179,1.121),(3.745,4.208,1.121),(3.767,4.209,1.126),
             (3.79,4.21,1.137),(3.812,4.21,1.133),(3.817,4.21,1.119)],.0039,f.black,8)
    p.turned((3.817,4.21,1.117),[(.021,0),(.021,.003),(.017,.004)],f.steel,22)
    p.turned((3.817,4.21,1.121),[(.013,0),(.013,.001)],f.black,22)
    # A worn, screwed-on rating plate on the back of the casting.
    i=len(p.vertices)
    p.box((.117,.0,.171),(.004,.046,.06),f.steel)
    p.box((.119,.0,.171),(.0006,.041,.055),f.black)
    for z in (.151,.191):
        p.fastener(.119,0,z,.0024,f.steel,f.ink,1)
    for words,z,width in [('SWIFT',.181,.025),('115 V   60 Hz',.17,.031),('05718',.161,.024)]:
        typesetter(p)(words,width,lambda u,v:(.11955,u,z+v),f.bone)
    p.pose(i,3.125,5.416,1.117,.217)


def service(o,f):
    from Pastry import cake
    cushion(o,f)
    cake(o,f)
    # Only the opaque cotton, cardstock and ceramic are batched with tableware.
    # Neither additions nor pruning touch the imported split normals of the till.
    p=Panel('Striped huck towel, diner checks and lime station','ware.breakfast',.37)
    Press(p,f).set_out()
    station(p,f)
    towel(p,f)
    cabling(p,f)
    extend(o['silver.counter.place'],p)
    p=Panel('Beverage glass and grinder','ware.cloche',.407)
    grinder(p,f)
    cloche(p,f)
    shake(p,f)
    extend(o['silver.counter.coffee'],p)


def joinery(o,f):
    from Pastry import clear_pie
    clear_pie(o)
    enamel(o,f)
    # Subdivide the path of the lead while keeping the connector and grommet fixed.
    from mathutils import Vector
    lead=Panel('Flexible mains lead','malt.lead',.32)
    path=[Vector(t)for t in [(.141,0,.068),(.17,0,.068),(.189,.002,.052),(.204,.014,.014),
          (.225,.029,.004),(.253,.04,.00363),(.31,.053,.00363),(.363,.048,.00363),
          (.43,.022,.00363),(.469,.019,.00363),(.494,.025,.008),(.508,.036,.021),
          (.523,.036,.023),(.536,.036,.014),(.535,.036,.001)]]
    for _ in range(2):
        path=[path[0]]+[p.lerp(q,t) for p,q in zip(path,path[1:]) for t in (.25,.75)]+[path[-1]]
    lead.sweep(path,.0036,f.black,9)
    lead.pose(0,3.125,5.416,1.117,.217)
    extend(o['redbird.counter'],lead)
