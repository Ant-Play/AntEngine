"""Countertop selector, chrome napkin dispensers, stoneware and table service."""
from Panels import Panel
from Banquettes import BAYS,TOP,renew
from Buildings import prune,extend
from CoachSurface import arc,samples
from Place import napkin,coffee
from math import sin,cos,tau,pi,exp

def selector(p,f):
    # Wallbox laid out with front normal toward the aisle (+X), a gutter at
    # the back for low-voltage wiring, and a crowned die-cast escutcheon.
    p.press([(0,0,0,.113,.199,.029),(.013,0,0,.116,.202,.031)],f.black)
    p.press([(.008,0,0,.112,.202,.029),(.016,0,0,.121,.209,.037),
             (.03,0,0,.122,.21,.036),(.051,0,0,.113,.202,.035)],f.chrome)
    p.press([(.041,-.004,0,.112,.203,.035),(.092,-.007,0,.108,.201,.031),
             (.123,-.019,0,.096,.198,.027),(.246,-.043,0,.075,.194,.023),
             (.272,-.044,0,.071,.19,.021),(.299,-.046,0,.063,.18,.034),
             (.313,-.046,0,.047,.164,.035),(.318,-.047,0,.017,.148,.014)],f.jade)
    # Lit legend behind the music slips. Each key projects independently.
    def front(u,v,d=0):
        return (.093-.056*v+d+.004*(1-u*u),.177*u,.106+.148*v)
    f.print_area(p,'selector',lambda u,v:front(2*u-1,v,.004),22,8)
    for v in (.018,.953):
        p.sweep([front(u,v,.006)for u in samples(-1,1,19)],.0044,f.chrome,9)
    for u in (-1,1):
        p.sweep([front(u,v,.0062)for v in samples(0,1,14)],.0057,f.chrome,9)
    p.sweep([front(0,v,.0049)for v in samples(0,.76,8)],.0016,f.chrome,8)
    p.box((.102,0,.074),(.025,.363,.046),f.ink)
    for j in range(16):
        y=(j-7.5)*.0221
        m=f.enamel if j in (0,7,8,15)else f.ceramic
        p.press([(.057,.109,y,.016,.009,.003),(.064,.111,y,.02,.0097,.003),
                 (.081,.105,y,.021,.0096,.003),(.088,.103,y,.017,.009,.003)],m,4)
        p.box((.125,y,.072),(.002,.011,.0021),f.brass)
    for s in (-1,1):
        p.sweep([(.109,s*.178,.049),(.103,s*.194,.082),(.086,s*.196,.126),(.038,s*.191,.261),
            (.021,s*.184,.291),(-.011,s*.173,.31),(-.048,s*.151,.319)],.0084,f.chrome,11)
        for j in range(4):
            y=.091+.012*j
            p.sweep([(.028,s*y,.259),(.016,s*y,.281),(-.008,s*y,.305)],.004,f.brass,7)
        for j in range(4):
            p.sweep([(-.091,s*.198,.094+.024*j),(.039-j*.004,s*.198,.094+.024*j)],.004,f.steel,8)
        p.roll((.03,s*.055,.273),(1,0,.327),[(0,.021),(.009,.021),(.012,.018)],f.chrome,36,True)
        p.roll((.042,s*.055,.277),(1,0,.327),[(0,.014),(.002,.014)],f.black,24,True)
        p.box((.045,s*.055,.277),(.003,.019,.003),f.steel)
    p.roll((.029,0,.276),(1,0,.327),[(0,.017),(.01,.017),(.018,.011)],f.glow,28,True)
    p.sweep([(-.1,.098,.061),(-.15,.104,.025),(-.207,.106,.005),(-.261,.117,.005),
        (-.279,.119,-.016),(-.308,.119,-.118)],.0042,f.black,7)

def shaker(p,f,x,y,m):
    p.turned((x,y,0),[(.019,0),(.023,.002),(.025,.008),(.024,.023),(.022,.062),
               (.019,.071),(.019,.077)],m,26)
    p.turned((x,y,.069),[(.02,0),(.021,.003),(.021,.014),(.019,.019),(.014,.021)],f.chrome,28)
    for a in arc(6)[:-1]:
        p.turned((x+.009*cos(a),y+.009*sin(a),.09),[(.0016,0),(.0012,.0004)],f.ink,7)

def relish(p,f):
    # Pressed wire caddy with matching refillable bottles.
    p.press([(0,0,0,.105,.101,.018),(.006,0,0,.109,.105,.021),(.008,0,0,.109,.105,.021)],f.steel)
    yellow=f.plain('Creole mustard',(.764,.396,.031),.392)
    for j in (-1,1):
        x=-.041
        y=.047*j
        body=f.enamel if j==1 else yellow
        p.turned((x,y,.008),[(.035,0),(.039,.003),(.04,.011),(.04,.037),(.039,.043),(.039,.122),
            (.04,.126),(.04,.143),(.037,.151),(.027,.159),(.021,.162)],body,44)
        for h in (.169,.172,.175):
            p.turned((x,y,h),[(.025,0),(.026,.0016),(.025,.003)],f.ceramic,36)
        p.turned((x,y,.174),[(.025,0),(.023,.005),(.011,.011),(.005,.041),(.003,.043)],f.ceramic,36)
        if j==1:
            f.print_area(p,'catsup',lambda u,v:(x+.0396*cos(1.811*(u-.5)),y+.0396*sin(1.811*(u-.5)),.052+.074*v),17)
        else:
            for z in (.061,.13):
                p.turned((x,y,z),[(.0392,0),(.0392,.005)],f.ceramic,36)
            p.roll((x+.038,y,.094),(1,0,0),[(0,.023),(.003,.022)],f.enamel,32,True)
            for k in (-1,0,1):p.box((x+.0411,y,.094+.008*k),(.001,.031-.005*abs(k),.0028),f.ceramic)
        shaker(p,f,.061,.043*j,f.ceramic if j==1 else f.base)
    for z in (.027,.05):
        path=[(.105,.099,z),(-.105,.099,z),(-.105,-.099,z),(.105,-.099,z),(.105,.099,z)]
        p.sweep(path,.0029,f.chrome,9)
    for s in (-1,1):
        p.sweep([(.105,s*.099,.005),(.105,s*.099,.057),(.015,s*.099,.061),
                 (.015,s*.099,.201),(.015,s*.086,.223),(.015,0,.223)],.0032,f.chrome,9)

def selectors(o,f):
    p=Panel('Starliner record selectors','selectors',.326)
    for i,bay in enumerate(BAYS):
        for fn,x,y,angle in [(selector,-4.638,.047,.018*i-.034),(relish,-4.003,-.086,.026-i*.07),
                            (napkin,-3.934,.177,pi+.12*i)]:
            k=len(p.vertices)
            fn(p,f)
            p.pose(k,x,bay+y,TOP,angle)
    renew(o['room.redbird.place'],p)
    return ['room.redbird.place']

def service(o,f):
    ob=o['silver.counter.place']
    if not prune(ob,lambda mat,a,b:b.x<-2):raise ValueError('Booth place settings missing')
    p=Panel('Cup service','boothware',.331)
    for i,y in enumerate(BAYS):
        for x,dy,rot in ((-3.545,-.164,-.75+.32*i),(-3.31,.219,.333+.35*i)):
            k=len(p.vertices);coffee(p,f);p.pose(k,x,y+dy,TOP,rot)
    extend(ob,p)
    # The old welt was a second mesh registering to the angular back. Hang the
    # new fitted upholstery's return stitching and the loose table cards here.
    p=Panel('Seat returns and menu folders','finish',.31)
    for i,y in enumerate(BAYS):
        for sign in (-1,1):
            p.sweep([(-2.603,y+sign*(.953+.076*t),.629+.522*t) for t in samples(0,1,13)],.0039,f.bone,7)
            for y0 in (.126,.306):
                for z in (.556,.609):
                    p.fastener(-2.601,y+sign*(.77+y0),z,.0072,f.steel,f.black,1)
        k=len(p.vertices)
        w=.078
        p.press([(0,0,0,.053,.093,.008),(.007,0,0,.052,.092,.008),(.015,0,0,.045,.088,.007)],f.black)
        for side in (1,-1):
            def at(u,v):return (side*(.041-.039*v),side*w*(2*u-1),.012+.225*v)
            f.print_area(p,('pie','menu','roast')[i],at)
            for t in (0,1):p.sweep([at(t,v)for v in (0,1)],.0025,f.brass,8)
        p.sweep([(0,-w,.237),(0,w,.237)],.0031,f.brass,8)
        p.pose(k,-4.31,y+.173,TOP,.15-.29*i)
    renew(o['silver.counter.welt'],p)
    return ['silver.counter.place','silver.counter.welt']
