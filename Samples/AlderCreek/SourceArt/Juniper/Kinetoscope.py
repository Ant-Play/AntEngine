"""Orpheum's mechanical miniature railway. Everything moves in a real recess, in metres."""
from math import cos,sin,pi,tau,sqrt
import random
import bpy
from CoachSurface import Shell,arc,samples
from Coupe import typesetter
from Buildings import extend


def build(group,export,o,pal,work):
    if group!='Orpheum':return
    rng=random.Random(70172)
    brass=pal.materials['Brushed champagne brass']
    lacquer=pal.materials['Bottle green enamel']
    metal=pal.materials['Patinated bronze']
    lamp=pal.materials['Warm marquee opal']
    def paint(label,tint,lit=0,gloss=.624):
        return pal.plain('Night train '+label,tint,gloss,.043,
            tuple(v*lit for v in tint)if lit else None,double=True)
    dark=paint('coal',(.009,.012,.024),.137)
    ruby=paint('ruby',(.287,.018,.012),.152,.29)
    bank=paint('embankment',(.017,.047,.046),.221)
    sky=paint('sky',(.033,.066,.167),.612)
    peach=paint('apricot',(.827,.277,.086),.614)
    ridge=paint('peaks',(.116,.069,.138),.754)
    snow=paint('alpenglow',(.549,.318,.305),.871)
    glass=paint('illuminated panes',(.77,.434,.10),2.40)
    moon=paint('moon',(.886,.668,.345),1.704)
    white=paint('carving',(.687,.534,.329),.48)
    smoke=paint('steam',(.433,.372,.38),.542)
    p=Shell('Night train | coin theatre','orpheum.theatre.case',.81)
    mark=typesetter(p)
    # Laminated art-deco walnut pedestal, projecting false front and brass mouldings.
    p.box((0,.098,.491),(2.316,.532,.941),lacquer)
    p.box((0,.117,.047),(2.442,.603,.092),dark)
    for z in (.142,.851,.91):
        p.box((0,.08,z),(2.378,.571,.019),brass)
    for k in range(37):
        x=(k-18)*.059
        p.tube([(x,-.164,.171),(x,-.164,.828)],.019,brass if k%9==0 else metal,12)
    p.box((0,-.228,.928),(2.498,.314,.08),metal)
    p.box((0,-.223,.983),(2.521,.338,.036),brass)
    p.box((0,-.233,1.009),(2.47,.277,.019),dark)
    for sign in (-1,1):
        p.box((1.192*sign,.063,1.754),(.132,.604,1.594),lacquer)
        for j in range(4):
            p.turned((sign*(1.121+j*.036),-.249,1.015),[(.022,0),(.023,.073),(.014,.088),
                (.014,1.296),(.021,1.314),(.023,1.396)],brass,16)
    p.box((0,.076,2.463),(2.397,.582,.132),lacquer)
    p.box((0,.061,2.577),(2.573,.68,.116),metal)
    p.box((0,.105,2.663),(2.238,.535,.069),brass)
    p.box((0,.386,1.738),(2.361,.039,1.547),sky)
    p.box((0,.103,1.042),(2.236,.564,.084),dark)
    for k in range(31):
        x=(k-15)*.073
        p.oval((x,-.226,2.488),(.017,.017,.017),lamp,7,13)
    p.box((0,-.247,2.498),(1.26,.076,.244),ruby)
    for z in (2.395,2.602):p.box((0,-.29,z),(1.215,.014,.007),brass)
    mark('Alder Creek Night Train',.957,lambda u,h:(u,-.291,2.503+h),white,True)
    for i in range(84):
        x=rng.uniform(-1.103,1.103);z=rng.uniform(1.786,2.365);r=rng.uniform(.002,.008)
        p.roll((x,.365,z),(0,-1,0),[(0,r),(.005,r*.69)],white,8,True)
    # Multiple scenic flats with actual depth and cut silhouettes.
    for shift,base,z,mat in ((.275,1.742,.276,ridge),(.176,1.451,.243,bank),(.089,1.273,.068,dark)):
        ridge_point=lambda x:base+z*(.57*cos(5*x+11*base)+.29*cos(12*x+12*base)+.18*sin(34*x+base))
        for i in range(72):
            x=-1.142+2.284*i/72
            u=x+2.284/72
            a,b=ridge_point(x),ridge_point(u)
            p.panel([(x,shift,1.096),(u,shift,1.096),(u,shift,b),(x,shift,a)],mat)
            if shift>.235 and a>1.836:
                p.panel([(x,shift-.002,a-.023),(u,shift-.002,b-.033),(u,shift-.002,b),(x,shift-.002,a)],snow)
    for i in range(20):
        x=rng.uniform(-1.066,1.066);h=rng.uniform(.154,.497)
        p.tube([(x,.092,1.126),(x,.092,1.124+h)],.007,dark)
        for j in range(4):
            z=1.203+h*.143*j;r=.087-j*.014
            p.panel([(x-r,.087,z),(x+r,.087,z),(x,.087,z+h*.457)],lacquer)
    for x in (-.911,-.766,.571,.727,.894):
        p.box((x,.032,1.31),(.142,.071,.24),ridge)
        p.emboss([(x-.093,1.428),(x+.093,1.428),(x,1.513)],-.018,.095,dark)
        for sign in (-1,1):p.box((x+sign*.032,-.01,1.35),(.027,.019,.048),glass)
    for z in (1.063,1.096,1.131):
        p.box((0,-.159,z),(2.289,.093,.018),brass)
    for j in range(56):
        x=-1.09+.04*j
        p.box((x,-.172,1.076),(.016,.121,.056),metal)
    for sign in (-1,1):
        for z in (.332,.69):
            p.roll((sign*.527,-.222,z),(0,-1,0),[(0,.021),(.008,.018)],brass,17,True)
    p.box((0,-.219,.501),(1.159,.059,.485),lacquer)
    mark('ONE    TICKET    -    ONE    JOURNEY',.879,lambda u,h:(u,-.251,.627+h),white)
    p.box((0,-.274,.413),(.14,.076,.12),brass)
    p.box((0,-.313,.431),(.101,.007,.017),dark)
    for i in range(2):
        x=.214 if i else -.214
        p.roll((x,-.248,.414),(0,-1,0),[(0,.051),(.031,.051),(.038,.041)],brass,34,True)
        p.roll((x,-.283,.414),(0,-1,0),[(0,.034),(.009,.033)],ruby,32,True)
    p.finish(export)
    # Each moving element is an independent mesh, centred on the same machine origin.
    p=Shell('Night train | moonrise','orpheum.theatre.moon',.37)
    p.roll((-.483,.327,1.932),(0,-1,0),[(0,.127),(.016,.127),(.019,.124)],moon,65,True)
    p.finish(export)
    p=Shell('Night train | swifts','orpheum.theatre.flock',.31)
    for i in range(7):
        x=.813-.066*i;h=1.881+.157*sin(.724*i)
        p.hose([(x+t,.143,h+abs(t)*.653-9*t*t)for t in samples(-.049,.049,13)],.0045,dark,6)
    p.finish(export)
    p=Shell('Night train | locomotive and coach','orpheum.theatre.rail',.374)
    # Local X grows to the right from the tender. Y is the track depth.
    p.box((-.712,-.12,1.233),(.714,.131,.059),dark)
    p.box((-.918,-.118,1.368),(.278,.128,.229),ruby)
    p.box((-.918,-.12,1.494),(.297,.158,.031),metal)
    for i in range(4):p.box((-1.018+i*.066,-.186,1.402),(.042,.009,.096),glass)
    p.box((-.684,-.117,1.38),(.125,.131,.251),ruby)
    p.box((-.684,-.118,1.514),(.152,.154,.028),dark)
    p.box((-.687,-.186,1.44),(.077,.009,.091),glass)
    p.roll((-.627,-.126,1.337),(1,0,0),[(0,.077),(.243,.077),(.261,.065)],lacquer,27,True)
    for k in range(3):
        p.roll((-.574+.074*k,-.126,1.337),(1,0,0),[(0,.08),(.013,.08)],brass,26)
    p.turned((-.436,-.127,1.389),[(.022,0),(.022,.059),(.053,.093),(.053,.111)],metal,21)
    p.oval((-.367,-.12,1.361),(.023,.029,.024),glass,9,18)
    for j in range(6):
        x=-.999+.113*j
        r=.051 if j<3 else .063
        p.roll((x,-.16,1.143+r),(0,-1,0),[(0,r),(.046,r),(.052,r-.005)],dark,28,True)
        p.roll((x,-.211,1.143+r),(0,-1,0),[(0,r*.84),(.006,r*.841)],brass,27,True)
        for k in range(6):
            a=k*tau/6
            p.hose([(x,-.219,1.143+r),(x+.761*r*cos(a),-.219,1.143+r+.761*r*sin(a))],.0043,metal,6)
    p.box((-.55,-.228,1.199),(.311,.009,.013),peach)
    for i in range(7):
        r=.019+.006*i
        p.oval((-.434-.038*i,-.111,1.538+.037*i),(.977*r,.71*r,r),smoke,7,15)
    p.finish(export)
    print('THEATRE ready',flush=True)

