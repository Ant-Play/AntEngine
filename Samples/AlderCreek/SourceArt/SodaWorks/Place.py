"""Individual place settings. Local datum is the polished stone, not the menu card."""
from math import cos, sin, pi, tau
from Buildings import prune, extend
from Panels import Panel
from CoachSurface import arc, samples
from Coupe import typesetter


def napkin(p, f):
    # Underfold dispenser. Recess and reveal behind the free edge of a folded paper.
    paper = f.plain('Linen white',(.76,.716,.624),.84)
    p.press([(0,0,0,.068,.067,.011),(.008,0,0,.07,.069,.013)],f.black)
    p.press([(.008,0,0,.07,.069,.011),(.01,0,0,.073,.071,.014),(.016,0,0,.073,.071,.014),
             (.022,0,0,.070,.069,.012),(.148,0,0,.07,.069,.012),(.161,0,0,.067,.066,.013),
             (.167,0,0,.062,.061,.015),(.171,0,0,.053,.052,.018)],f.steel)
    p.box((-.071,0,.084),(.004,.115,.113),f.black)
    for sign in (-1,1):
        p.sweep([(-.074,.058*sign,.027),(-.074,.059*sign,.131),(-.072,.054*sign,.141),
                 (-.072,0,.142)],.0023,f.chrome)
        p.sweep([(-.07,.068*sign,.032),(.056,.068*sign,.032)],.00155,f.chrome)
    p.box((-.073,0,.083),(.002,.109,.102),paper)
    for j in range(5):
        p.box((-.074-.00031*j,0,.114-.003*j),(.00067,.107,.022),paper)
    p.sheet(samples(-1,1,32),samples(0,1,9),lambda u,v:(
            -.075-.027*v*v-.0016*sin(u*12)*v, u*.053,
            .123-.052*v+.006*u*u*v+.0016*sin(17*u)*v),(-1,0,0),paper)
    for z in (.019,.145):
        p.sweep([(-.071,-.051,z),(-.071,.051,z)],.002,f.chrome)
    mark=typesetter(p)
    mark('Redbird',.071,lambda a,b:(-.071,-a,.152+b),f.black,True)


def coffee(p,f):
    body = f.ceramic
    p.turned((0,0,0),[(.038,0),(.04,.001),(.041,.003),(.044,.005),(.061,.008),
             (.078,.017),(.083,.018),(.084,.02),(.083,.022),(.08,.022),
             (.071,.019),(.057,.013),(.04,.009),(.035,.008),(.032,.007),(.029,.006)],body,56)
    p.sweep([(.076*cos(t),.076*sin(t),.021)for t in arc(60)],.001,f.green,7)
    p.turned((0,0,.006),[(.026,0),(.029,.001),(.031,.007),(.035,.009),
             (.039,.013),(.043,.023),(.044,.038),(.045,.061),(.047,.075),
             (.047,.079),(.046,.081),(.044,.0817),(.042,.081),(.041,.079),
             (.04,.073),(.039,.068),(.038,.052)],body,56)
    for z,r in ((.076,.0465),(.072,.0459)):
        p.sweep([(r*cos(t),r*sin(t),z)for t in arc(60)],.0011 if z>.075 else .0006,f.green,7)
    p.sweep([(.041+.026*sin(t),0,.05+.022*cos(t))for t in samples(0,pi,18)],.0065,body,10)
    # Meniscus rises at the wall. A fine incomplete band of crema breaks it up.
    p.turned((0,0,.074),[(.039,0),(.0402,.002),(.039,.0026),(.036,.0007),(.024,.0005)],
             f.plain('Morning roast',(.044,.016,.004),.147),56)
    foam=f.plain('Crema',(.308,.127,.032),.315)
    for a,b in ((.12,1.84),(2.19,2.59),(2.8,4.92)):
        p.sweep([(.037*cos(t),.037*sin(t),.0756)for t in samples(a,b,21)],.00056,foam,5)
    # Bowl, pressed edge, neck and widening handle of a stamped teaspoon.
    path = [(0,.0003,.019),(.003,.007,.015),(.01,.010,.012),(.024,.011,.012),
            (.036,.007,.014),(.043,.0035,.016),(.053,.003,.017),(.101,.0038,.019),
            (.123,.0055,.021),(.132,.006,.021),(.136,.004,.021),(.138,.0005,.021)]
    for side in (-1,1):
        start=len(p.vertices)
        for j,(x,b,h) in enumerate(path):
            for u in samples(-1,1,8):
                p.vertices.append((x-.047,-.052+b*u,h+.006*(u*u)*(j<5)+side*.0006))
        for i in range(len(path)-1):
            for j in range(8):
                k=start+9*i+j
                p.face((k,k+9,k+10,k+1)[::side],f.chrome,True)


def set_places(o, f):
    ob=o['silver.counter.place']
    def clear(mat,a,b):
        if 2.9<a.x and b.x<3.25 and (3.78<a.y and b.y<4.3 or 5.78<a.y and b.y<6.3):
            return True
        return a.x>3.39 and 6.117<a.y and b.y<6.29
    if not prune(ob,clear):
        raise ValueError('Missing china')
    p=Panel('At the counter','ware',.32)
    napkin(p,f)
    p.pose(0,3.512,6.19,1.117,.079)
    for x,y,angle in ((2.998,4.094,-.038),(3.042,6.013,-.772)):
        k=len(p.vertices)
        coffee(p,f)
        p.pose(k,x,y,1.117,angle)
    extend(ob,p)
