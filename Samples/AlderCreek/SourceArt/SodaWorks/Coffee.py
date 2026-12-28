"""The working side of two group espresso service, grounded on the 1 m steel deck."""
from math import cos, sin, tau, pi
from CoachSurface import samples
from Coupe import typesetter
from Buildings import extend, prune
from Panels import Panel


def demitasse(p,f,x,y,z,angle,body,stripe,turned=True):
    start = len(p.vertices)
    p.turned((0,0,0),[(.022,0),(.024,.001),(.024,.004),(.025,.007),(.031,.013),
        (.034,.021),(.037,.034),(.038,.058),(.039,.063),(.038,.065),(.036,.066),
        (.034,.065),(.033,.061),(.032,.038),(.029,.023),(.024,.015),(.018,.012)],body,36)
    p.sweep([(.0375*cos(t),.0375*sin(t),.052)for t in samples(0,tau,40)],.00137,stripe,6)
    p.sweep([(.036-.018*cos(t),.0,.034+.018*sin(t))for t in samples(pi*.47,pi*1.49,18)],
            .0043,body,8)
    if turned:
        p.vertices[start:] = [(a,-b,.066-h) for a,b,h in p.vertices[start:]]
    p.pose(start,x,y,z,angle)


def manometer(p,f,x,y,z,mark):
    p.roll((x,y,z),(-1,0,0),[(0,.042),(.01,.042),(.014,.041),(.016,.039),
           (.016,.0365),(.013,.035)],f.chrome,48,True)
    p.roll((x-.013,y,z),(-1,0,0),[(0,.035),(.001,.035)],f.bone,48,True)
    for k in range(33):
        t=-2.27+k*.142
        p.sweep([(x-.0145,y+r*sin(t),z+r*cos(t)) for r in ((.023 if k%4==0 else .028),.031)],
                .00087 if k%4==0 else .00044,f.ink,4)
    mark('BAR',.012,lambda a,b:(x-.015,y-a,z-.011+b),f.ink)
    p.sweep([(x-.016,y+.006,z-.004),(x-.016,y-.021,z+.014)],.0011,f.red,6)
    p.roll((x-.014,y,z),(-1,0,0),[(0,.0035),(.003,.0035)],f.black,12,True)


def groups(p,f):
    # Detachable brass basket, rubber seal, twin outlet and shortened wood handle.
    for side in (-1,1):
        y = .13*side
        p.turned((-.144,y,0),[(.024,.225),(.035,.23),(.044,.24),(.047,.264),(.045,.281),
                 (.057,.288),(.057,.301),(.048,.309),(.056,.337)],f.chrome,48)
        p.turned((-.144,y,.275),[(.047,0),(.048,.001),(.048,.008),(.047,.009)],f.black,44)
        for s in (-1,1):
            p.sweep([(-.144,y,.229),(-.144,y+s*.014,.219),(-.144,y+s*.022,.218),
                     (-.144,y+s*.023,.21)],.0056,f.steel)
        axis = (-1,-.27*side,-.095)
        at = (-.172,y,.253)
        p.roll(at,axis,[(.007,.012),(.017,.015),(.036,.014),(.057,.012),(.064,.017)],f.chrome,24,True)
        p.roll(at,axis,[(.061,.016),(.067,.02),(.096,.017),(.168,.019),(.177,.022),
               (.183,.021),(.187,.017)],f.black,28,True)
        p.roll(at,axis,[(.179,.022),(.181,.022)],f.brass,22,True)
        # Metal nests around the volumetric controls, with two unlit keys and one glowing pilot.
        p.box((-.241,y,.394),(.016,.153,.061),f.black)
        for j in range(-2,3):
            yy=y+.028*j
            p.roll((-.248,yy,.394),(-1,0,0),[(0,.011),(.004,.011),(.006,.0095)],f.chrome,20,True)
            p.roll((-.254,yy,.394),(-1,0,0),[(0,.009),(.002,.008)],
                   f.red if j==2 else f.bone,20,True)
            if j!=2:
                p.box((-.2565,yy,.394),(.001,.0065,.005),f.black)
                p.box((-.2565,yy,.39),(.001,.01,.0009),f.black)
        # Mechanical rotary steam valve and an insulated, articulated wand.
        yy=side*.281
        p.roll((-.236,yy,.398),(-1,0,0),[(0,.04),(.01,.039),(.022,.022)],f.chrome,44,True)
        p.roll((-.258,yy,.398),(-1,0,0),[(0,.021),(.016,.031),(.031,.031),(.036,.024)],
               f.black,32,True)
        for t in samples(0,tau,12)[:-1]:
            p.sweep([(-.275,yy+.029*sin(t),.398+.029*cos(t)),(-.288,yy+.029*sin(t),.398+.029*cos(t))],
                    .0039,f.black,7)
        p.roll((-.294,yy,.398),(-1,0,0),[(0,.013),(.002,.013)],f.brass,22,True)
        p.turned((-.195,yy,.288),[(.011,0),(.022,.012),(.022,.021),(.019,.033),(.024,.052)],f.chrome,24)
        p.sweep([(-.195,yy,.293),(-.196,yy,.263),(-.201,yy,.252),(-.212,yy,.248),
                 (-.258,yy,.239),(-.274,yy,.227),(-.28,yy,.215),(-.273,yy,.16),(-.261,yy,.126)],.0057,f.chrome,12)
        p.roll((-.208,yy,.249),(-1,0,-.208),[(0,.009),(.004,.012),(.045,.012),(.051,.009)],f.black,16,True)
        p.roll((-.266,yy,.14),(.326,0,-1),[(0,.009),(.017,.009),(.021,.006)],f.steel,16,True)
        demitasse(p,f,-.144,y,.102,side*2.21,f.ceramic,f.red,False)


def machine(p,f):
    start = len(p.vertices)
    mark = typesetter(p)
    for x in (-.202,.216):
        for y in (-.29,.29):
            p.turned((x,y,0),[(.029,0),(.029,.008),(.024,.01),(.024,.039)],f.black,24)
            p.turned((x,y,.011),[(.027,0),(.028,.003),(.029,.024)],f.chrome,24)
    # Polished tray and removable grid, total depth 580 mm.
    p.press([(.034,.006,0,.273,.341,.027),(.041,.005,0,.28,.348,.027),
             (.084,.005,0,.28,.348,.027),(.094,.005,0,.277,.345,.027)],f.steel)
    p.box((-.124,0,.095),(.259,.65,.006),f.ink)
    for j in range(42):
        y=-.3075+.015*j
        p.sweep([(-.254,y,.099),(.006,y,.099)],.0027,f.chrome,7)
    for x in (-.24,-.153,-.035):
        p.sweep([(x,-.322,.098),(x,.322,.098)],.0028,f.steel,8)
    p.press([(.091,.14,0,.144,.344,.016),(.306,.14,0,.144,.344,.016),(.346,.119,0,.168,.359,.019)],f.steel)
    # Cast end cheeks contain the hot end of the tank.
    for side in (-1,1):
        y=side*.334
        p.press([(.086,.012,y,.264,.022,.013),(.112,.012,y,.267,.022,.013),
                 (.126,.039,y,.234,.022,.013),(.137,.074,y,.197,.022,.013),
                 (.164,.092,y,.178,.022,.013),(.247,.092,y,.178,.022,.013),
                 (.279,.069,y,.204,.022,.013),(.315,-.012,y,.284,.022,.013),
                 (.421,-.012,y,.284,.022,.013),(.466,.012,y,.26,.022,.013)],f.red,7)
        for i in range(17):
            p.box((.003+.0128*i,side*.356,.208),(.005,.002,.084),f.black)
        p.box((-.005,side*.356,.389),(.439,.004,.005),f.brass)
    p.press([(.313,.015,0,.248,.326,.017),(.32,.015,0,.257,.326,.019),
             (.45,.015,0,.257,.326,.019),(.469,.017,0,.244,.325,.021)],f.red,8)
    for z in (.321,.337,.449,.459):
        p.box((-.245,0,z),(.012,.64,.006),f.chrome)
    p.box((-.01,0,.177),(.014,.603,.143),f.black)
    for y in (-.284,.284):
        p.fastener(-.018,y,.2,.006,f.steel,f.ink)
    mark('Pacific',.19,lambda a,b:(-.018,-a,.172+b),f.brass,True)
    manometer(p,f,-.242,0,.395,mark)
    groups(p,f)
    # Cup warmer, safety rails and a deliberately incomplete top row.
    p.press([(.463,.008,0,.257,.354,.013),(.474,.008,0,.257,.354,.013),
             (.479,.008,0,.25,.348,.013)],f.steel)
    for x in (-.211,.226):
        p.sweep([(x,-.32,.479),(x,-.32,.521),(x,-.312,.529),(x,.312,.529),
                 (x,.32,.521),(x,.32,.479)],.0059,f.chrome,10)
    for i in range(6):
        for j in range(3 if i not in (1,4) else 1):
            demitasse(p,f,-.123+j*.132+.009*sin(i*3+j),-.259+.104*i,.479,
                      .22*sin(i*2-j)+pi,f.ceramic,f.green)
    p.pose(start,4.788,5.416,1.0,0)


def backsplash(obj,f):
    from Trade import preserve_edge_finish
    # Remove the old dummy toaster and large black/white panels. The existing
    # ceiling fixtures, counter, stonework and calibrated pendant lights stay.
    count = prune(obj,lambda m,a,b: (a.x>4.4 and 4.6<a.y and b.y<6.1 and b.z<1.41) or
                  (a.x>5.13 and .97<a.z and b.z<1.89))
    if count<70*8:
        raise ValueError('Expected housing and separate tile shells')
    preserve_edge_finish(obj)
    p=Panel('Fired backsplash and working deck','back.service',.59)
    grout=f.plain('Sand grout',(.211,.186,.145),.81)
    porcelain=f.milled('Craquelure',(.827,.818,.744),.26,0,140)
    lining=f.milled('Bottle glaze',(.135,.317,.286),.207,0,136)
    p.box((5.166,4.198,1.419),(.027,6.144,.869),grout)
    for j in range(11):
        z=1.027+.079*j
        for i in range(41):
            y=1.06+.154*i+(j%2)*.077
            if y<1.19 or y>7.198:
                continue
            k=len(p.vertices)
            depth=.006+.0006*sin(i*2+j*67)
            p.press([(0,0,0,.075,.037,.002),(.003,0,0,.075,.037,.002),
                     (depth,0,0,.072,.034,.002)],lining if j in (0,8,10) else porcelain,steps=2)
            p.vertices[k:]=[(5.153-h,y+a,z-b) for a,b,h in p.vertices[k:]]
    p.box((4.785,5.787,.99),(.696,3.106,.02),f.steel)
    p.box((5.126,4.172,1.038),(.018,6.012,.079),f.steel)
    extend(obj,p)


def barista(o,f):
    from Trade import preserve_edge_finish
    obj = o['silver.counter.coffee']
    if not prune(obj,lambda mat,a,b: a.y>4.54 and b.y<6.21 and b.z<1.75):
        raise ValueError('Expected warmer trim')
    preserve_edge_finish(obj)
    f.red=f.milled('Claret porcelain',(.515,.126,.079),.25,0,154)
    f.green=f.plain('Green rim',(.037,.13,.088),.26)
    f.ceramic=f.plain('Demitasse',(.812,.746,.617),.255)
    p=Panel('Pacific espresso • two groups','barista.two',.51)
    machine(p,f)
    extend(obj,p)
