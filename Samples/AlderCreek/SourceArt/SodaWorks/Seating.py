"""Redbird No. 5. Fixed bell base, rotating box seat and sewn two-tone return back."""
from math import cos, sin, pi, tau, exp, sqrt
from CoachSurface import samples, arc
from Panels import Panel

# Measured in metres. Collision in TownLayout follows the full swept seat.
CENTRES = [(2.09, 1.94+1.03*i) for i in range(5)]
ANGLES = (.196, -.11, -.418, .064, .34)


def mounting(p, f):
    chrome, steel, black = f.chrome, f.steel, f.black
    # 70 mm post with a 191 mm stamped skirt, rolled toe and separate pad.
    p.turned((0,0,0),[(.095,.001),(.096,.003),(.096,.007),(.091,.01)],black,64)
    p.turned((0,0,0),[(.094,.006),(.0955,.008),(.0955,.013),(.094,.015),
        (.091,.016),(.09,.021),(.087,.025),(.072,.03),(.061,.036),
        (.051,.044),(.045,.056),(.044,.062),(.041,.063),(.04,.068)],chrome,64)
    p.turned((0,0,0),[(.035,.056),(.035,.609)],steel,56)
    p.turned((0,0,0),[(.039,.065),(.04,.067),(.04,.07),(.039,.071)],black,44)
    for z in (.082,.54,.551):
        p.turned((0,0,z),[(.035,0),(.037,.002),(.037,.006),(.035,.008)],chrome,44)
    p.turned((0,0,.567),[(.037,0),(.042,.005),(.043,.016),(.048,.022),
              (.059,.026),(.061,.033),(.061,.04)],black,48)
    p.turned((0,0,.603),[(.068,0),(.076,.003),(.077,.01),(.076,.014)],steel,52)
    p.turned((0,0,.615),[(.074,0),(.074,.009),(.087,.016),(.105,.018),(.105,.026)],black,48)
    # The foot loop is welded into a fork, it does not float around the stem.
    p.turned((0,0,.263),[(.039,0),(.042,.005),(.043,.054),(.041,.061),(.039,.063)],chrome,48)
    for s in (-1,1):
        p.roll((0,.04*s,.292),(0,s,0),[(0,.009),(.006,.009),(.01,.008)],black,6,True)
    bend = [(.018,.026,.30),(.052,.087,.292),(.078,.132,.268),
            (.087,.145,.261),(.096,.153,.257),(.106,.156,.255)]
    hoop = [(.119+.108*cos(a),.157*sin(a),.255) for a in samples(-pi*.5,pi*.5,52)]
    p.sweep([(x,-y,z)for x,y,z in bend]+hoop+bend[::-1],.014,chrome,16)
    for j in range(-8,9):
        t=j*.084
        p.sweep([(.119+(.108+.0139*sin(a))*cos(t),(.157+.0139*sin(a))*sin(t),
                  .255+.0139*cos(a)) for a in samples(-1.32,1.39,8)],.00068,steel,5)


def box_seat(p, f, i):
    # A top panel cut on the flat. Its grain follows the hide across the centre,
    # not concentric UV bands. Gather only near the seam, ease out into the crown.
    def contour(a,scale,z):
        c,s = cos(a),sin(a)
        r = scale / (abs(c)**4.35 + abs(s)**4.35)**(1/4.35)
        return .006+.198*c*r, .203*s*r*(1+.052*c), z
    angles = arc(112)[:-1]
    def wrinkles(a):
        return (.0018*sin(39*a+3*i+1.91*cos(7*a))+.0012*sin(27*a+2*i)
                +.00078*sin(69*a))*(.63+.37*cos(a*3+i))
    def top(a,r):
        x,y,_ = contour(a,r,0)
        dip = .015*exp(-((x+.013-.016*cos(i))/.125)**2 - ((y-.021*sin(i))/.118)**2)
        scuff = .0046*exp(-((x-.16)/.056)**2-((y+.085)/.079)**2)
        return x,y,.773-.019*r**5-.009*r**16-dip*(1+.17*cos(i))-scuff+wrinkles(a)*exp(-((r-.947)/.075)**2)
    def rim(a,r,z):
        return contour(a,r+wrinkles(a)*3.8*sin((z-.651)*28.),z+.00095*cos(10*a+i))
    specs = [( .637,.794),(.64,.904),(.646,.94),(.65,.942),(.653,.943)]
    p.skin([[contour(a,r,z) for a in angles] for z,r in specs], f.black)
    p.skin([[contour(a,r,z) for a in angles] for z,r in ((.647,.942),(.649,.963),
        (.652,.97),(.663,.973),(.666,.967),(.669,.926))], f.chrome)
    side = [[rim(a,r,z) for a in angles] for z,r in ((.664,.926),(.667,.977),(.676,1.0),
            (.69,1.008),(.707,1.009),(.725,1.004),(.737,.994),(.743,.986))]
    # Use the very same cut for the top and gusset, including the strained areas.
    # A flat cap here would show under the welt at eye height.
    side.append([top(a,.983)for a in angles])
    p.skin(side,f.hide,.60,caps=False,shift=(i*.163,i*.127))
    p.skin([[top(a,r) for a in angles] for r in ( .983,.968,.945,.922,.897,.86,.814,.762,
        .70,.64,.565,.485,.395,.31,.22,.15,.084,.035)], f.hide,.60,caps=False,
        project=True,shift=(.519+i*.131,.44+i*.193))
    p.face(range(len(p.vertices)-len(angles),len(p.vertices)),f.hide,True,
           [(.519+i*.131+x/.60,.44+i*.193+y/.60) for x,y,_ in p.vertices[-len(angles):]])
    p.sweep([top(a,.983) for a in arc(144)],.0031,f.welt,9)
    for h,r,mat in ((.671,.993,f.welt),(.663,.977,f.steel)):
        p.sweep([rim(a,r,h) for a in arc(144)], .003 if h>.67 else .00155,mat,8)
    for j in range(147):
        def pt(t):
            x,y,z = top(t,.945)
            return x,y,z+.00027
        p.sweep([pt(tau*(j+s)/147) for s in (0,.37,.72)],.00053,f.thread,4)


def return_back(p, f, i):
    # The wrap is bent plywood. Both faces have separate crown, foam, edge roll
    # and quilting. Seam coordinates track the chevron cut, including its piping.
    poles = samples(-1,1,76)
    def cut(u):
        return .226+.435*sqrt(.0036+u*u)
    def surf(u,t,sign):
        y = u*(.205+.014*t-.005*exp(-t*28)-.016*exp((t-1)*30))
        z = .808+.263*t + u*u*(.021-.039*t) + .005*cos(2*pi*u)*(t**6)
        bow = -.176+.081*u*u-.044*t
        cushion = (1-abs(u)**16)*(sin(t*pi)**.29)
        stitch = exp(-((t-cut(u))/.019)**2)
        channel = (.5+.5*cos((u+.881)*pi*8))**7
        ripple = .0016*sin(40*u+i+t*6)*exp(-t*15)
        depth = .011 + (.026 if sign>0 else .017)*cushion - stitch*.0035
        if t<cut(u):
            depth += (.004-.012*channel)*cushion*min(1,(cut(u)-t)*15)
        return bow+sign*(depth+ripple),y,z
    boundary = [(u,0) for u in poles]+[(1,t) for t in samples(0,1,22)[1:]]+[
        (u,1) for u in reversed(poles[:-1])]+[(-1,t) for t in samples(1,0,22)[1:-1]]
    for sign in (1,-1):
        # Split the cover exactly along the seam to prevent a stair-step outline.
        for high in (False,True):
            start = len(p.vertices)
            steps = [0,.006,.015,.035,.063,.10,.153,.221,.32,.44,.57,.70,.81,.889,.935,.968,.988,.997,1]
            for v in steps:
                for u in poles:
                    t = cut(u)+(1-cut(u))*v if high else v*cut(u)
                    p.vertices.append(surf(u,t,sign))
            n = len(poles)
            for j in range(len(steps)-1):
                for k in range(n-1):
                    a = start+j*n+k
                    ids = (a,a+1,a+1+n,a+n)
                    uv = [(p.vertices[q][1]/.60+.47+i*.179,p.vertices[q][2]/.60+.121*i) for q in ids]
                    p.face(ids[::sign], f.welt if high else f.hide,True,uv[::sign])
        p.sweep([surf(u,cut(u),sign) for u in poles],.0029,f.darkwelt,9)
        pts = [surf(u,t,sign) for u,t in boundary]
        p.sweep(pts+[pts[0]],.0027,f.welt,8)
        for j in range(54):
            pts = []
            for u in [-.953+(j+d)*1.907/54 for d in (0,.34,.71)]:
                x,y,z = surf(u,cut(u)+.029,sign)
                pts.append((x+sign*.00032,y,z))
            p.sweep(pts,.00056,f.thread,5)
    p.skin([[surf(u,t,sign) for u,t in boundary] for sign in (-1,1)],f.hide,.6,caps=False)
    # Pair of bent aluminium straps return underneath the pan. Add a rib down the centre.
    for s in (-1,1):
        y = s*.126
        path = [(-.066,.63),(-.145,.63),(-.171,.632),(-.187,.637),(-.196,.649),(-.199,.67),
                (-.197,.758),(-.19,.802),(-.184,.835),(-.19,.873),(-.196,.915)]
        p.sweep([(x,y,z) for x,z in path],.0122,f.chrome,14)
        p.sweep([(x-.011,y,z)for x,z in path[4:]],.00225,f.steel,8)
        for t in (.118,.352):
            x,yy,z = surf(.60*s,t,-1)
            p.roll((x+.005,yy,z),(-1,0,0),[(0,.016),(.018,.016),(.023,.014)],f.chrome,24,True)
            p.fastener(x-.022,yy,z,.008,f.steel,f.ink)
        p.turned((-.096,y,.608),[(.011,0),(.012,.01),(.012,.018)],f.steel,6)
    # Punched ferrule in the rear crown.
    x,_,z = surf(0,.748,-1)
    p.roll((x+.003,0,z),(-1,0,0),[(0,.023),(.006,.024),(.008,.022)],f.brass,36,True)
    p.roll((x-.005,0,z),(-1,0,0),[(0,.019),(.001,.019)],f.darkwelt,36,True)
    return x-.0065,z


def seats(f):
    from Coupe import typesetter
    p = Panel('Redbird • five upholstered swivels', 'silver.counter.seams', .54)
    mark = typesetter(p)
    f.hide = f.surface('leather_red_02',(.619,.59,.59),.424,.58,'Oxblood shoulder')
    f.welt = f.surface('leather_white',(1,.86,.68),.46,.65,'Biscuit inset')
    f.darkwelt = f.plain('Burgundy edge binding',(.118,.006,.003),.39)
    for i,(x,y) in enumerate(CENTRES):
        start = len(p.vertices)
        mounting(p,f)
        p.pose(start,x,y,0,0)
        start = len(p.vertices)
        box_seat(p,f,i)
        u,z = return_back(p,f,i)
        mark('R',.015,lambda a,b:(u,-a,z+b),f.bone,True)
        p.pose(start,x,y,0,ANGLES[i])
    return p
