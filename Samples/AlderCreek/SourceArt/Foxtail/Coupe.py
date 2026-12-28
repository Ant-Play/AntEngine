"""Canyon hardtop. Local X runs from the rear bumper to the nose. Metres, Z up."""
import math
from math import cos,sin,sqrt,pi,tau,exp
from mathutils import Vector
from CoachSurface import Shell, samples as steps, blend, ease, arc
from RunningGear import AXLES, TRACK, Z
from RoadProfile import road_z

# Interpolate measured cross sections with a tangent per station. Keeping the
# tangent in metres/metre prevents drift when adding a station near a seam.
def spline(table,x):
    if x<=table[0][0]:return table[0][1]
    for i in range(1,len(table)):
        if x<=table[i][0]:
            a,b=table[i-1],table[i]
            c,d=table[max(0,i-2)],table[min(len(table)-1,i+1)]
            dx=b[0]-a[0]
            t=(x-a[0])/dx
            m=(b[1]-c[1])/(b[0]-c[0])
            n=(d[1]-a[1])/(d[0]-a[0])
            return (1-t)**2*((1+2*t)*a[1]+t*dx*m)+t*t*((3-2*t)*b[1]-(1-t)*dx*n)
    return table[-1][1]

def bump(x,width):
    return exp(-(x/width)**2)

def point(a,b,t):return tuple(blend(x,y,t) for x,y in zip(a,b))

def ring(part,path,r,metal,n=9):
    part.hose(path+[path[0]],r,metal,n)

def rounded(width,height,r,n=9):
    # Counter-clockwise perimeter starting at the right-hand edge.
    a=width*.5-r;b=height*.5-r
    out=[]
    for i,(x,y) in enumerate(((a,b),(-a,b),(-a,-b),(a,-b))):
        out.extend([(x+r*cos(t),y+r*sin(t)) for t in steps(i*pi/2,(i+1)*pi/2,n)])
    return out

def badge(p,fn,w,h,r,material,edge=None,thick=.004):
    pts=[fn(a,b) for a,b in rounded(w,h,r,6)]
    if pts[0][0]<0:pts.reverse()
    p.panel(pts,material)
    if edge:ring(p,pts,thick,edge,8)

L=2.366
DOOR=(-.851,.763)
def rail(x):
    return spline([(-L,.928),(-2.04,.983),(-1.581,1.006),(-1.263,.992),(-.97,.952),(-.49,.902),
                   (.18,.888),(.819,.904),(1.58,.90),(2.05,.878),(L,.814)],x)

def beam(x):
    return spline([(-L,.879),(-2.27,.914),(-2.016,.938),(-1.474,.96),(-1.04,.947),(-.26,.917),
                  (.42,.918),(1.21,.941),(1.59,.943),(2.115,.914),(2.281,.911),(L,.882)],x)

def belt(x):
    return .807+.018*bump(x+1.61,.534)-.026*ease((abs(x)-1.943)/.38)-.025*ease((abs(x)-2.23)/.14)

def lower(x):
    dx=min(abs(x-c) for c in AXLES)
    if dx<.402:return Z+.398*sqrt(max(0.,1-(dx/.402)**2))
    return Z-.162*ease((dx-.402)/.06)+.12*ease((abs(x)-1.869)/.501)

def flank(x,z):
    # Return under rocker, shallow negative sweep through the door, two
    # continuous press lines, then a rolled shoulder into the waist.
    high=rail(x)
    h=high-z
    base=beam(x)
    dt=math.hypot(x-min(AXLES,key=lambda u:abs(u-x)),max(0.,z-Z))
    volume=.019*bump(dt-.408,.038)
    return (base+.005*math.sin(x*1.8)-.091*ease((.457-z)/.279)-.013*bump(z-.359,.069)
         -.016*bump(h-.189,.082)+.009*bump(h-.102,.019)+.007*bump(z-.302,.013)
         -.029*ease((.092-h)/.092)+volume)

def aperture(p,f,s):
    for x0,dr in zip(AXLES,(-1,1)):
        def curve(a,r,off):
            z=Z+(.398+r)*sin(a)
            x=x0+(.402+r)*cos(a)
            return (x,s*(flank(x,z)+off),z)
        angles=steps(-.24,pi+.24,84)
        p.sheet(angles,[0,.37,.71,1],lambda a,t:curve(a,-.012+.032*t,.002+.006*sin(pi*t)),(0,s,0),f.body)
        p.sheet(angles,[0,.085,.217,.595,1],lambda a,t:curve(a,-.012,.002-.245*t),(0,0,-1),f.well)
        p.hose([curve(a,-.008,.0025) for a in angles],.004,f.bright,8)
        # The inner tub terminates at the sill. A closed disc here would extend
        # below both the compressed tread and the surveyed road.
        for y in (.617,.637):
            section=[(x0+.38*cos(a),s*y,Z+.38*sin(a)) for a in steps(-.34,pi+.34,76)]
            p.panel(section if s<0 else section[::-1],f.well)
        p.sheet(steps(-.34,pi+.34,76),[.617,.637],
            lambda a,y:(x0+.38*cos(a),s*y,Z+.38*sin(a)),(0,0,1),f.well)
        for a in steps(.18,pi-.18,8):
            p.roll(curve(a,.011,.004),(0,s,0),[(0,.003),(.002,.003)],f.nickel,8,True)

def skin(p,f,s):
    def outer(x,z,thick=0):return x,s*(flank(x,z)+thick),z
    # The drop at either end of the shut line follows the stamped door skin.
    def seam(x,h):
        return x+(.042 if x<0 else -.036)*ease((.433-h)/.192)+.022*ease((h-.773)/.159)
    for lo,hi in ((-L,DOOR[0]-.0028),(DOOR[0]+.0028,DOOR[1]-.0028),(DOOR[1]+.0028,L)):
        xs=set(steps(lo,hi,46))
        for c in AXLES:
            if lo<c<hi:
                xs.update(c+.402*cos(a) for a in steps(0,pi,84))
                for side in (-1,1):
                    xs.update(c+r*side for r in steps(.402,.474,9))
        xs=sorted({round(x,7) for x in xs})
        def surface(x,t):
            height=rail(x)
            z=blend(lower(x),height,t)
            u=x
            if abs(lo)<1:u+=(seam(lo,z)-lo)*ease((lo+.242-x)/.242)
            if abs(hi)<1:u+=(seam(hi,z)-hi)*ease((x-hi+.242)/.242)
            z=blend(lower(u),rail(u),t)
            return outer(u,z,-.003*(1-ease(t*50)))
        # Keep tight supporting rows on the leading edge of the shoulder.
        p.sheet(xs,[0,.009,.021,*steps(.038,.97,38),.985,.995,1],surface,(0,s,0),f.body,(1.7,.92))
        p.sheet(xs,[0,1],lambda x,t:point(surface(x,0),(x,s*.700,lower(x)+.018),t),(0,0,-1),f.well)
        for x,direction in ((lo,-1),(hi,1)):
            if abs(x)>1:continue
            p.sheet([0,.04,.25,1],steps(0,1,34),lambda t,u:(surface(x,u)[0],surface(x,u)[1]-s*t*.062,surface(x,u)[2]),(direction,0,0),f.rocker)
    for x in DOOR:
        p.sheet([-.011,.011],steps(.185,rail(x)+.016,40),
            lambda k,z:outer(seam(x,z)+k,z,-.008),(0,s,0),f.gap)
    aperture(p,f,s)
    for z,w,m in ((.222,.019,f.rocker),(.249,.006,f.nickel),(.259,.0025,f.bright)):
        p.hose([outer(x,z,.001) for x in steps(-.948,.946,54)],w,m)
    # A fine double coachline, with real breaks around the door.
    for a,b in ((-2.306,-.851),(-.851,.763),(.763,2.273)):
        grid=steps(a+.009,b-.007,82)
        def stripe(x,t):
            y=rail(x)-.098-.012*bump(x+1.355,.489)
            for slit in DOOR:x+=(seam(slit,y)-slit)*ease(1.-abs(x-slit)/.276)
            return outer(x,y+t,.0028)
        for lowerT,high,mat in ((.003,.0078,f.champagne),(-.005,-.0018,f.champagne)):
            p.sheet(grid,[lowerT,high],stripe,(0,s,0),mat)
    x=-.648;z=rail(x)-.143
    p.oval(outer(x,z,.001),(.132,.008,.039),f.rocker,12,38)
    p.oval(outer(x,z,.006),(.099,.009,.026),f.gap,12,34)
    handle=[(-.116,.0,-.001),(-.114,.016,.0),(-.098,.027,.003),(-.068,.029,.007),
            (.071,.031,.014),(.091,.027,.013),(.102,.017,.009),(.106,0,.009)]
    p.hose([outer(x+u,z+h,off+.01) for u,off,h in handle],.011,f.nickel,14)
    p.roll(outer(x-.068,z-.051),(0,s,0),[(0,.011),(.006,.012),(.008,.009)],f.bright,28,True)
    p.box(outer(x-.068,z-.051,.008),(.002,.003,.011),f.gap)
    for x,z,length,mat in ((2.01,.573,.133,f.amber),(-2.093,.663,.104,f.red)):
        p.oval(outer(x,z,.002),(length*.57,.009,.025),f.hub)
        p.oval(outer(x,z,.009),(length*.49,.009,.018),mat)
    if s==-1:
        ring(p,[outer(-1.98+.089*cos(a),.748+.089*sin(a),.001) for a in arc(67)[:-1]],.0028,f.gap)

def deckz(x,u=0.):
    # u runs outwards from the centreline, in metres.
    hood=ease((x-.877)/.212)*ease((L-x)/.23)
    rear=ease((-x-1.625)/.34)
    return rail(x)+.031*(1-(u/belt(x))**2)+hood*(.047*bump(abs(u),.417)
        +.014*bump(abs(u)-.502,.031)-.017*bump(abs(u)-.642,.097))+.019*rear

def top(p,f):
    # A continuous longitudinal ridge carried across both front wings.
    for side in (-1,1):
        def sweep(x,t):
            w=flank(x,rail(x));a=t*pi*.5
            v=blend(belt(x),w,sin(a))
            z=rail(x)+.031*sin(pi*t)**1.35+.019*ease((-x-1.625)/.34)*(1-t)
            return (x,side*v,z)
        xs=steps(-L,L,144)
        p.sheet(xs,steps(0,1,18),sweep,(0,0,1),f.body,(3,.25))
        for front in (True,False):
            start,end=(.921,L) if front else (-L,-1.768)
            def lid(x,t):
                y=belt(x)*t
                wind=(1-t*t)*(.145 if front else -.103)
                x2=x+wind*ease(1-abs(x-(start if front else end))/.342)
                return x2,side*y,deckz(x2,y)
            grid=steps(start,end,80 if front else 40)
            p.sheet(grid,steps(0,1,34),lid,(0,0,1),f.body,(2.,.75))
            p.hose([lid(x,.913) for x in grid],.0035,f.gap,8)
            p.hose([lid(x,.919) for x in grid],.0018,f.rocker,7)
        for x0,a,delta in ((.921,.145,-.02),(-1.768,-.103,.015)):
            def bridge(t,u):
                y=belt(x0)*t
                x=x0+a*(1-t*t)+(u-1.)*(.224 if x0>0 else -.266)
                return x,side*y,deckz(x,y)
            p.sheet(steps(0,1,32),steps(0,1,8),bridge,(0,0,1),f.body)
            if x0>0:
                p.hose([bridge(t,.998) for t in steps(0,.91,39)],.0032,f.gap,8)
                for i in range(25):
                    u=.155+.024*i
                    p.hose([bridge(t,.744) for t in [u,u+.017]],.005,f.gap,6)
        p.hose([(x,side*(belt(x)-.003),rail(x)+.008) for x in steps(-1.181,.775,65)],.007,f.nickel,10)
    p.box((-.29,0,.212),(2.51,1.68,.074),f.well)
    for s in (-1,1):
        p.hose([(-2.405,s*.57,.189),(-2.23,s*.57,.195),(-1.85,s*.44,.183),(-.96,s*.44,.178)],.037,f.hub,20)
        p.roll((-2.413,s*.57,.189),(-1,0,0),[(-.152,.05),(.009,.05),(.016,.046),(.009,.04),(-.10,.04)],f.nickel,42)
        p.roll((-2.411,s*.57,.189),(-1,0,0),[(-.064,.04),(-.057,.04)],f.gap,30,True)


def glasshouse(p,f):
    # Reuse the exact rails for the glass, body and wire weatherstrips.
    def roof(u,t):
        x=blend(-1.012-.052*(1-u*u),.201+.088*(1-u*u),t)
        return x,u*(.642+.018*sin(t*pi)),1.292+.0495*(1-u*u)+.034*sin(pi*t)-.011*(1-t)
    p.sheet(steps(-1,1,52),steps(0,1,41),roof,(0,0,1),f.body,(1.5,1.2))
    p.sheet(steps(-1,1,17),steps(0,1,12),lambda u,t:(*roof(u,t)[:2],roof(u,t)[2]-.030),(0,0,-1),f.felt)
    def pane(front,u,t):
        x=(.765+.14*(1-u*u)) if front else (-1.602-.139*(1-u*u))
        y=u*belt(x)
        a=(x,y,deckz(x,y)+.008)
        xx,yy,zz=point(a,roof(u,1 if front else 0),t)
        return xx+(.024 if front else -.018)*sin(t*pi),yy+.0155*u*sin(t*pi),zz+.018*sin(t*pi)
    for front in (False,True):
        d=1 if front else -1
        p.sheet(steps(-1,1,48),steps(0,1,24),lambda u,t:pane(front,u,t),(d,0,1),f.glass)
        for t in (0,1):
            for off,r,mat in ((-.004,.017,f.black),(.0025,.009,f.bright)):
                p.hose([(x+d*off,y,z+off) for x,y,z in [pane(front,u,t) for u in steps(-1,1,49)]],r,mat)
        # Dropped drip channel around the curved lower rubber.
        p.sheet(steps(-1,1,28),[0,1],lambda u,t:(*pane(front,u,0)[:2],pane(front,u,0)[2]-.08*t),(d,0,0),f.rocker)
    for s in (-1,1):
        def side(u,t):
            x0=blend(-1.192,.675,u)
            x1=blend(-.777,.122,u)
            v=(x1+1.012)/1.213
            x,y,z=point((x0,s*belt(x0),rail(x0)+.012),roof(s,v),t)
            return x,y+s*(.014*sin(t*pi)-.005),z-.021*t
        p.sheet(steps(0,1,42),steps(0,1,22),side,(0,s,0),f.sideglass)
        for topRail in (True,False):
            for inward,r,m in ((.0,.016,f.black),(.013,.005,f.bright)):
                p.hose([(x,y+s*inward,z) for x,y,z in [side(u,float(topRail)) for u in steps(0,1,55)]],r,m)
        for at in (.19,.822):
            slant=-.04 if at<.5 else .062
            for off,r,m in ((.0,.009,f.black),(.008,.0043,f.nickel)):
                p.hose([(x,y+s*off,z) for x,y,z in [side(at+slant*t,t) for t in steps(0,1,23)]],r,m)
        for front in (False,True):
            def pillar(u,t):
                x,y,z=point(pane(front,s,t),side(float(front),t),u)
                return x,y+s*(.009+.019*sin(u*pi)),z+.011*sin(pi*u)
            p.sheet(steps(0,1,12),steps(0,1,28),pillar,(0,s,.3),f.body)
            p.sheet(steps(0,1,6),steps(0,1,24),lambda u,t:(pillar(u,t)[0],pillar(u,t)[1]-.045*s,pillar(u,t)[2]),(0,-s,0),f.dash)
            for u in (0,1):
                p.sheet([0,1],steps(0,1,24),lambda v,t:(pillar(u,t)[0],pillar(u,t)[1]-.045*s*v,pillar(u,t)[2]),(1 if front else -1,0,0),f.black)
                p.hose([pillar(u,t) for t in steps(0,1,28)],.009,f.nickel)
            p.sheet(steps(0,1,12),[0,1],lambda a,t:point(pillar(a,1),roof(s,(pillar(a,1)[0]+1.012)/1.213),t),(0,0,1),f.body)
            p.hose([pillar(t,.0) for t in steps(0,1,17)],.013,f.body,10)
        def lip(t,theta):
            x,y,z=roof(s,t)
            return x,s*(abs(y)+.034*sin(theta)),z-.032*(1-cos(theta))
        p.sheet(steps(0,1,62),steps(0,1.72,14),lip,(0,s,1),f.body)
        p.hose([lip(t,1.65) for t in steps(0,1,55)],.007,f.nickel,9)
        # Sport mirrors, painted teardrop shell over the chrome adjustment bracket.
        p.oval((.539,s*.868,.941),(.093,.029,.018),f.black)
        p.hose([(.57,s*.859,.948),(.517,s*.967,.982),(.474,s*.988,1.016)],.019,f.body,12)
        p.oval((.496,s*.995,1.043),(.100,.103,.064),f.body)
        def mirror(a,t):
            return (.378-.046*s*a+.118*(a*a+t*t),s*.996+a,1.046+t)
        p.oval((.407,s*.995,1.046),(.019,.102,.063),f.black)
        pts=[mirror(.094*cos(a),.054*sin(a)) for a in arc(48)[:-1]]
        p.panel(list(reversed(pts)),f.bright)
        ring(p,pts,.006,f.black)
        for xs in [0,.017,.031]:
            p.hose([(.487+xs,s*(.984+.084*cos(t)),1.033+.064*sin(t)) for t in steps(.1,.98,14)],.0021,f.rocker,6)
    for center in (.392,-.458):
        def wiper(a,t,h):
            x,y,z=pane(True,a,t)
            return x+h,y,z+h
        q=wiper(center-.181,.041,.015)
        p.roll(q,(1,0,1),[(-.01,.017),(.013,.016),(.019,.012)],f.hub,14,True)
        p.hose([q,wiper(center-.057,.076,.016),wiper(center+.122,.14,.019)],.007,f.hub,10)
        p.hose([wiper(u,.107+.113*(u-center),.009) for u in steps(center-.268,center+.492,24)],.007,f.black,8)
        p.hose([wiper(u,.107+.113*(u-center),.015) for u in steps(center-.232,center+.428,22)],.0037,f.nickel,7)

def trim(p,f):
    def arcEnd(d,y):
        return d*(L+.025*(1-(y/.844)**2)-.042*ease((abs(y)-.63)/.257))
    # Dark box recessed behind pierced slats and serviceable headlights.
    for d in (-1,1):
        rear=d<0
        topEdge=rail(L*d)
        def face(y,z,t=0):return arcEnd(d,y)+d*t,y,z
        grid=steps(-.797,.797,76)
        p.sheet(grid,[.253,.343,.471,.68,topEdge],lambda y,z:face(y,z,-.055),(d,0,0),f.gap)
        for s in (-1,1):
            def corner(a,t):
                z=blend(lower(d*L),topEdge,t)
                x1,y1,z1=face(.797*s,z,-.004)
                return blend(d*L,x1,a)+d*.024*sin(a*pi),s*(blend(flank(d*L,z),.797,a)+.018*sin(a*pi)),z
            p.sheet(steps(0,1,16),steps(0,1,27),corner,(d,s,0),f.body)
            def cap(t,u):
                x=d*L
                y=blend(belt(x),flank(x,rail(x)),sin(t*pi*.5))
                z=rail(x)+.031*sin(pi*t)**1.35+.019*ease((-x-1.625)/.34)*(1-t)
                xx,yy,zz=point((x,s*y,z),corner(1-t,.999),u)
                return xx,yy,zz+.002*sin(u*pi)
            p.sheet(steps(0,1,18),steps(0,1,7),cap,(d,0,.1),f.body)
            # Return backing at the corner all the way down to the valance.
            p.sheet(steps(.742,.852,8),steps(.268,topEdge-.001,9),
                lambda y,z:(d*(L-.039),s*y,z),(d,0,0),f.rocker)
        # Horizontal front and tail returns. The rear quarter turns up in a small spoiler lip.
        def hem(y,u):
            z=deckz(d*L,min(abs(y),belt(d*L)))
            return point((d*L,y,z),face(y,topEdge-.052,-.004),u)
        p.sheet(grid,steps(0,1,8),hem,(d,0,1),f.body)
        # Narrow bevel running back from the leading edge.
        p.hose([hem(y,.032) for y in grid],.005,f.body)
        for s in (-1,1):
            x=d*L
            p.panel([(x,s*belt(x),deckz(x,belt(x))),corner(.999,.999),face(s*.797,topEdge-.052,-.004),
                     (x,s*.797,deckz(x,belt(x)))],f.body)
            p.hose([corner(.987,t) for t in steps(.351,.988,18)],.009,f.rocker)
        p.sheet(grid,steps(.411,.528 if rear else .493,6),lambda y,z:face(y,z,.003),(d,0,0),f.body)
        p.sheet(grid,steps(.244,.351,6),lambda y,z:face(y,z,-.059),(d,0,0),f.rocker)
        def railPt(a,t):
            # Return at the ends around the front of the fender.
            y=.926*sin(a);z=.416+.067*cos(t)
            x=d*(L-.014+.107*(1-abs(sin(a))**12)+.017*sin(t)-.296*(1-cos(a))**8)
            return x, y+sin(a)*.018*sin(t),z+.023*abs(sin(a))**7
        span=steps(-1.52,1.52,118)
        p.sheet(span,steps(0,pi,16),railPt,(d,0,0),f.nickel)
        for s in (-1,1):
            p.panel([railPt(1.52*s,u) for u in steps(0,pi,16)],f.hub)
        p.hose([railPt(a,1.35) for a in span],.012,f.black,9)
        p.hose([railPt(a,1.05) for a in span],.0037,f.bright,8)
        for s in (-1,1):
            p.hose([railPt(s*1.52,t) for t in steps(0,pi,16)],.008,f.hub)
            p.oval((d*2.435,s*.489,.393),(.042,.031,.082),f.nickel,12,25)
            p.oval((d*2.47,s*.489,.398),(.016,.018,.067),f.black,12,21)
        # Existing separate lettering remains on the original plate plane.
        def plate(y,z):return d*2.486,y,z+.349
        badge(p,plate,.337,.175,.011,f.plate,f.hub,.006)
        badge(p,lambda a,b:(2.488*d,a,.349+b),.311,.15,.008,f.ivory,f.rocker,.002)
        for y in (-.102,.102):
            for z in (.289,.406):
                p.roll((d*2.489,y,z),(d,0,0),[(0,.005),(.003,.005),(.006,.003)],f.nickel,9,True)
        if not rear:
            # Paired inset lamps sit inside the grille belt.
            boundary=rounded(1.595,.28,.048,15)
            for dz,offset,rad,m in ((0,-.007,.026,f.body),(0,.009,.0115,f.bright),(0,-.01,.007,f.hub)):
                ring(p,[face(y,.625+z+dz,offset) for y,z in boundary],rad,m,10)
            for i in range(14):
                z=.501+i*.0184
                p.hose([face(y,z,-.027) for y in steps(-.57,.57,19)],.0036,f.hub,7)
            for i in range(35):
                y=(i-17)*.032
                p.hose([face(y,z,-.035) for z in [.505,.741]],.003,f.black,6)
            for i in (-1,1):
                p.hose([face(y,.617+i*.021,-.012) for y in steps(-.521,.521,26)],.0045,f.bright)
            p.roll(face(0,.623,.002),(1,0,0),[(-.035,.053),(.012,.049),(.018,.043)],f.nickel,36,True)
            p.roll(face(0,.623,.002),(1,0,0),[(.015,.04),(.021,.037)],f.ruby,36,True)
            for r in (.035,.027):
                ring(p,[face(r*cos(a),.623+r*sin(a),.024) for a in arc(36)[:-1]],.0018,f.champagne,6)
            p.hose([face(y,.621+z,.026) for y,z in [(-.021,.009),(-.009,-.004),(0,.016),(.011,-.007),(.019,.002)]],.0026,f.bright,8)
            for s in (-1,1):
                p.hose([face(.048*s,.61,.026),face(.077*s,.628,.019),face(.191*s,.643,.015)],.0055,f.champagne)
                for y in (.504,.702):
                    c=face(y*s,.627,-.007)
                    p.roll(c,(1,0,0),[(-.063,.105),(.009,.101),(.019,.094),(.02,.091),(.004,.085)],f.bright,52)
                    p.roll(c,(1,0,0),[(-.032,.09),(.009,.083)],f.gap,52,True)
                badge(p,lambda a,b:face(s*.583+a,.298+b,-.046),.236,.061,.021,f.amber,f.bright)
                for j in range(14):
                    y=s*.583+(j-6.5)*.014
                    p.hose([face(y,.279,-.043),face(y,.315,-.043)],.0019,f.champagne,6)
            for j in range(6):
                p.hose([face(y,.256+j*.014,-.05) for y in steps(-.364,.364,22)],.005,f.gap,7)
        else:
            for s in (-1,1):
                badge(p,lambda a,b:face(s*.466+a,.689+b,-.008),.643,.215,.043,f.rocker,f.bright,.009)
                for n in range(3):
                    c=s*(.302+.179*n)
                    badge(p,lambda a,b:face(c+a,.689+b,.003),.157,.136,.024,f.red,f.hub)
                    for j in range(10):
                        p.hose([face(c+u,.64+j*.011,.01) for u in steps(-.066,.066,6)],.0023,f.ruby,6)
                p.hose([face(y,.845,sin(y*.4)*.003) for y in steps(0,s*.794,38)],.007,f.nickel)
                badge(p,lambda a,b:face(s*.361+a,.3+b,-.041),.151,.051,.016,f.plate,f.bright)
            p.roll((-2.389,0,.677),(-1,0,0),[(-.06,.05),(.012,.04),(.019,.036)],f.bright,32,True)
            for s in (-1,1):
                p.hose([(-2.402,0,.661),(-2.411,.044*s,.704),(-2.38,.14*s,.71)],.0045,f.gold)
            p.sheet(grid,steps(.812,.89,4),lambda y,z:face(y,z,-.004),(-1,0,0),f.body)


def running_gear(p,f):
    patches=[]
    for axis in AXLES:
        p.roll((axis,0,Z),(0,1,0),[(-.78,.044),(.78,.044)],f.well,18,True)
        for s in (-1,1):
            y=s*TRACK
            def spin(profile,mat,n=60,x=0,z=0,caps=False):
                p.roll((axis+x,y,Z+z),(0,s,0),profile,mat,n,caps)
            a=len(p.vertices)
            tire=[(-.085,.188),(-.102,.231),(-.112,.27),(-.111,.299),(-.092,.327),(-.078,.34)]
            for u in (-.068,-.034,0,.034,.068):
                tire.extend([(u-.003,.343),(u-.002,.337),(u+.002,.337),(u+.003,.343)])
            tire.extend([(.079,.34),(.099,.323),(.11,.301),(.113,.279),(.111,.264),(.107,.239),(.101,.215),(.092,.191),(.08,.182)])
            spin(tire,f.rubber,120)
            # Offset tread blocks at the shoulders and a small bulge in the loaded sidewalls.
            for k in range(79):
                for i in range(5):
                    start=len(p.vertices)
                    for r in (.340,.349):
                        for yy in (-.082+.033*i,-.053+.033*i):
                            for a0 in (0,.064):
                                theta=(tau*k/79+a0+abs(yy)*.688+.017*(i%2))*s
                                rr=r-max(0,abs(yy)-.06)*.19
                                p.vertices.append((axis+rr*cos(theta),y+s*yy,Z+rr*sin(theta)))
                    for face in [(4,6,7,5),(0,4,5,1),(2,3,7,6),(1,5,7,3),(0,2,6,4)]:
                        p.face([start+j for j in face],f.tread)
            for r,h,m in ((.297,.112,f.rubber),(.308,.108,f.tread),(.253,.111,f.tread),(.243,.110,f.tread),(.229,.105,f.rubber)):
                spin([(h-.005,r+.003),(h+.0008,r+.001),(h+.001,r-.001),(h-.004,r-.002)],m,96)
            for k in range(92):
                angle=tau*k/92
                p.hose([(axis+.31*cos(angle),y+s*.106,Z+.31*sin(angle)),(axis+.32*cos(angle+.017),y+s*.102,Z+.32*sin(angle+.017))],.0017,f.rubber,5)
            patches.append((a,len(p.vertices)))
            spin([(-.078,.181),(-.065,.196),(.076,.197),(.09,.205),(.097,.201),(.098,.195),(.095,.19),(.078,.183),(.026,.173)],f.bright,86)
            spin([(-.068,.187),(-.027,.187)],f.black,52,caps=True)
            spin([(-.019,.146),(-.014,.148),(-.006,.146),(-.006,.094),(.002,.09)],f.disc,70,caps=True)
            for r in (.142,.135,.107):
                spin([(-.0055,r+.0009),(-.005,r-.0007)],f.hub,64)
            for k in range(24):
                ang=tau*k/24
                spin([(-.008,.0036),(-.0038,.0036)],f.black,7,.129*cos(ang),.129*sin(ang),True)
            p.oval((axis-.118,y+s*.001,Z+.039),(.043,.019,.064),f.ruby,9,22)
            # Recessed alloy spokes leave the lobed iron rotor visible through the rim.
            for k in range(5):
                theta=tau*k/5+.075
                def ray(r,a,h):return axis+r*cos(theta+a),y+h*s,Z+r*sin(theta+a)
                profile=[(.057,.49,.084),(.071,.41,.089),(.091,.31,.083),(.13,.191,.071),(.154,.162,.06),(.177,.189,.061),(.187,.24,.074)]
                for sec in (-1,1):
                    for j in range(len(profile)-1):
                        r0,a0,h0=profile[j]
                        r1,a1,h1=profile[j+1]
                        p.panel([ray(r0,a0*sec,h0),ray(r1,a1*sec,h1),ray(r1,a1*sec,.021),ray(r0,a0*sec,.021)],f.hub)
                    p.hose([ray(r,a*sec,h) for r,a,h in profile],.0042,f.bright,7)
                def flute(u,j):
                    r,a,h=profile[j]
                    return ray(r,u*a,h+.006*cos(u*pi*.8))
                p.sheet(steps(-1,1,12),range(len(profile)),flute,(0,s,0),f.forged)
                p.hose([ray(r,0,h+.006) for r,a,h in profile],.002,f.hub,6)
                x,z=.0525*cos(theta),.0525*sin(theta)
                spin([(.077,.015),(.096,.014)],f.well,16,x,z,True)
                spin([(.095,.0105),(.108,.0109),(.111,.0078)],f.bright,6,x,z,True)
            spin([(.014,.072),(.065,.074),(.088,.065),(.091,.044),(.11,.039),(.112,.032)],f.hub,64,caps=True)
            spin([(.109,.04),(.118,.037),(.12,.032),(.121,.026)],f.bright,54,caps=True)
            spin([(.121,.028),(.123,.026)],f.ruby,44,caps=True)
            spin([(.122,.012),(.125,.011)],f.champagne,26,caps=True)
            p.hose([(axis+.154,y+s*.068,Z+.093),(axis+.15,y+s*.094,Z+.092)],.0047,f.black,7)
    return patches

def interior(p,f):
    from Greenhouse import upholstery
    # Retain the machined instruments and front seats, lowered into a new floor.
    # The rear seat base must fit under the sloped backlight.
    start=len(p.vertices)
    upholstery(p,f,False)
    for j in range(start,len(p.vertices)):
        x,y,z=p.vertices[j]
        reduction=.077+.049*ease((-x-.72)/.36)
        if abs(y)>.68:reduction+=.047
        p.vertices[j]=(x-.052,y*.977,z-reduction)
    p.box((-.261,0,.351),(2.387,1.605,.108),f.felt)
    for s in (-1,1):
        p.sheet(steps(-1.41,.734,48),[0,1],lambda x,t:(x,s*.794,blend(.296,rail(x)-.004,t)),(0,-s,0),f.leather)
        p.hose([(x,s*.786,rail(x)-.011) for x in steps(-1.41,.73,49)],.021,f.dash)
        # Armrests, upper latch, map pocket and two-piece seatbelt anchors.
        p.box((-.06,s*.693,.582),(.41,.11,.052),f.leather)
        p.hose([(-.251,s*.649,.607),(.109,s*.649,.606),(.156,s*.682,.667)],.013,f.nickel,9)
        p.box((-.71,s*.621,.818),(.051,.044,.072),f.dash)
        p.panel([(-.721,s*.61,.841),(-.674,s*.61,.841),(-.476,s*.084,.535),(-.527,s*.084,.535)],f.well)
        for x in (-.227,-1.031):
            p.oval((x-.15,s*.349,1.074 if x>-.6 else 1.013),(.086,.204,.087),f.leather,16,34)
        p.oval((-.34,s*.153,.588),(.038,.026,.047),f.black)
        p.oval((-.337,s*.154,.617),(.029,.023,.025),f.red)
    p.box((-.02,0,.491),(.953,.173,.197),f.dash)
    p.box((.169,0,.597),(.253,.133,.023),f.hub)
    p.hose([(.191,0,.585),(.179,0,.672),(.139,0,.769)],.012,f.bright,10)
    p.oval((.14,0,.779),(.035,.033,.033),f.ivory)
    p.box((.408,-.426,.692),(.076,.442,.156),f.forged)
    p.box((.365,-.426,.738),(.012,.069,.013),f.nickel)
    p.hose([(.29,0,1.239),(.263,0,1.184),(.209,0,1.179)],.011,f.hub,10)
    p.oval((.19,0,1.169),(.032,.129,.051),f.black)
    p.oval((.167,.0,1.171),(.014,.117,.041),f.forged)
    p.box((-1.29,0,.89),(.696,1.461,.041),f.felt)
    for y in (-.392,.392):
        p.oval((-1.277,y,.912),(.114,.168,.011),f.dash)
        for k in range(12):
            x=-1.358+k*.0148
            p.hose([(x,y-.084,.924),(x,y+.084,.924)],.002,f.hub,6)

def optics(p,f):
    # Transparent inner reflectors and a separate curved glass envelope.
    for s in (-1,1):
        for pos in (.504,.702):
            center=(L+.025*(1-(pos/.844)**2)-.042*ease((pos-.63)/.257)-.007,s*pos,.627)
            x,y,z=center
            for k in range(28):
                mid=tau*k/28
                def cup(a,t):
                    r=.08*t
                    return x+.011+.023*t*t+.0008*cos(a*28),y+r*cos(a),z+r*sin(a)
                p.sheet(steps(mid,mid+tau/28,3),steps(.13,1,6),cup,(1,0,0),f.bright if k%2 else f.disc)
            p.roll(center,(1,0,0),[(.009,.017),(.022,.015),(.027,.01)],f.nickel,20,True)
            p.roll(center,(1,0,0),[(.027,.01),(.032,.008)],f.dial,18,True)
            def lens(a,r):return x+.049-.013*r*r,y+r*.081*cos(a),z+r*.081*sin(a)
            p.sheet(arc(56),steps(.01,1,12),lens,(1,0,0),f.lens)
            ring(p,[lens(a,1.02) for a in arc(60)[:-1]],.0045,f.nickel)
            for k in range(-9,10):
                v=k*.008
                h=sqrt(.078**2-v*v)
                p.hose([(x+.047-.013*(v*v+t*t)/(.081**2),y+v,z+t) for t in steps(-h,h,12)],.00098,f.flute,5)
            for a in steps(0,1.5*pi,3):
                p.roll((x+.025,y+.083*cos(a),z+.083*sin(a)),(1,0,0),[(0,.0038),(.014,.003)],f.hub,10,True)


def finish(palette,production):
    import bpy
    from types import SimpleNamespace
    f=SimpleNamespace()
    def mat(slot,name,color,roughness,metal=0,alpha=None,coat=0,emission=None,double=False):
        current=bpy.data.materials.get(name) if production else None
        if current is None:
            current=palette.plain(name,color,roughness,metal,emission,double=double)
            node=current.node_tree.nodes['Principled BSDF']
            if coat:
                node.inputs['Coat Weight'].default_value=coat
                node.inputs['Coat Roughness'].default_value=.125
            if alpha is not None:
                current['antThinGlass']=True
                node.inputs['Alpha'].default_value=alpha
                current.diffuse_color=(*color,alpha)
        setattr(f,slot,current)
    mat('body','Baked lacquer pear',(.019,.163,.126),.245,.43,coat=.92)
    mat('rocker','Lower sill pear',(.011,.049,.036),.364,.47,coat=.58)
    mat('gap','Recess graphite',(.006,.007,.008),.726,double=True)
    mat('well','Graphite wheelhouse',(.011,.012,.014),.793,double=True)
    mat('black','Flocked weather seal',(.014,.015,.017),.607)
    mat('bright','Canyon polished nickel',(.728,.76,.784),.116,.971,double=True)
    mat('nickel','Vehicle nickel',(.67,.683,.698),.216,.946)
    mat('champagne','Canyon pinstriping',(.671,.491,.223),.269,.37)
    mat('ivory','Canyon ivory',(.705,.65,.481),.468,.076,double=True)
    mat('plate','Canyon plate background',(.447,.462,.433),.521,.105,double=True)
    mat('hub','Hub steel',(.257,.298,.306),.34,.847)
    mat('forged','Canyon forged spokes',(.39,.419,.425),.275,.81)
    mat('disc','Canyon rotor',(.239,.203,.164),.398,.887)
    mat('glass','Canyon windscreen',(.059,.136,.143),.092,.033,.225,double=True)
    mat('sideglass','Canyon side glass',(.037,.075,.074),.106,.027,.305,double=True)
    mat('lens','Canyon headlamp glass',(.388,.46,.452),.091,.021,.29,double=True)
    mat('flute','Canyon optical ribs',(.392,.46,.483),.205,.53)
    mat('red','Canyon signal polycarbonate',(.429,.014,.01),.17,.167,coat=.866,double=True)
    mat('ruby','Canyon diffuser',(.187,.007,.009),.261,.227,coat=.74)
    mat('amber','Canyon amber',(.538,.092,.004),.195,.265,coat=.89,double=True)
    mat('rubber','Vulcanized sidewalls',(.02,.02,.019),.713)
    mat('tread','Tread face',(.023,.021,.02),.777)
    mat('leather','Chestnut upholstery',(.178,.069,.026),.522)
    mat('piping','Wheat bolsters',(.272,.124,.057),.461)
    mat('felt','Cabin carpet',(.03,.019,.011),.942)
    mat('dash','Dashboard satin black',(.016,.015,.014),.451)
    mat('gold','Warmed brass script',(.665,.391,.147),.276,.821)
    mat('dial','Gauge lettering',(.931,.831,.615),.551,.105,emission=(.16,.109,.036))
    mat('stamp','Canyon lettering chalk',(.317,.304,.269),.747,double=True)
    mat('emboss','Canyon molded lettering',(.06,.06,.054),.677,double=True)
    f.signal=f.amber
    return f

def build(kind,f):
    p=Shell('Canyon | '+kind,'street.auto.pear' if kind=='body' else 'silver.motors.pear',1.12)
    patches=[]
    if kind=='body':
        for s in (-1,1):
            skin(p,f,s)
        top(p,f)
        glasshouse(p,f)
        trim(p,f)
        interior(p,f)
        patches=running_gear(p,f)
    else:
        optics(p,f)
        lettering(p,f)
    return p,patches

def place(p,patches):
    from MotorCourt import PARKING
    spec=next(a for a in PARKING if a[0]=='pear')
    _,x,y,d,*_=spec
    l,r=road_z(y-TRACK),road_z(y+TRACK)
    slope=(r-l)/(2*TRACK)
    p.vertices=[(x+d*u,y+d*v,(l+r)*.5-.008+z+slope*d*v) for u,v,z in p.vertices]
    for a,b in patches:
        for j in range(a,b):
            u,v,z=p.vertices[j]
            p.vertices[j]=(u,v,max(z,road_z(v)-.001))
    if patches:
        # Only tread vertices may enter the contact band.
        tread=set(v for begin,end in patches for v in range(begin,end))
        # Mirror tips overhang the kerb. Test them against the higher sidewalk.
        clearance=min(z-(road_z(v) if -9.9<=v<=-3.0 else .03) for i,(u,v,z) in enumerate(p.vertices) if i not in tread)
        if clearance<.025:raise ValueError(('underbody clearance',clearance))
    return p

def install(export,palette,group):
    f=finish(palette,True)
    kind={'MainStreet':'body','ShopGoods':'optics'}[group]
    p,contacts=build(kind,f)
    place(p,contacts)
    existing=next(item for item in export.all_objects if item.get("antId")==p.key)
    import bpy
    ob=p.finish(export,virtual=True)
    existing.data=ob.data
    existing.name=p.name
    bpy.data.objects.remove(ob,do_unlink=True)
    if kind=='body':
        # Stable paint coordinates are shared by the upper and lower body.
        mesh=existing.data
        from MotorCourt import PARKING
        _,cx,cy,orientation,*_=next(a for a in PARKING if a[0]=='pear')
        uv=mesh.uv_layers.active.data
        for face in mesh.polygons:
            if mesh.materials[face.material_index] not in (f.body,f.rocker):continue
            for loop in face.loop_indices:
                v=mesh.vertices[mesh.loops[loop].vertex_index].co
                u,t=(v.x-cx)*orientation,(v.y-cy)*orientation
                if abs(face.normal.z)>.74:uv[loop].uv=(.5+u/5,.733+t*.165)
                elif abs(face.normal.x)>.75:uv[loop].uv=(.5+t/5,(v.z+.08)/1.75)
                else:uv[loop].uv=(.5+u/5,(v.z+.08)/1.75)
        mesh.update()
    print('Rebodied',existing.name,len(existing.data.polygons),len(existing.data.materials),flush=True)


def typesetter(p):
    import bpy
    from pathlib import Path
    # Project flat cap triangles onto the manufactured surface. Text uses
    # the same embedded OFL fonts as the town's shop signs.
    cache={}
    def text(word,scale,place,mat,script=False):
        key=word,script
        if key not in cache:
            curve=bpy.data.curves.new('Foxtail casting', 'FONT')
            curve.body=word
            curve.resolution_u=4
            curve.align_x='CENTER';curve.align_y='CENTER'
            curve.font=bpy.data.fonts.load(str(Path(__file__).resolve().parent.parent/'Fonts'/('Lobster-Regular.ttf' if script else 'BebasNeue-Regular.ttf')),check_existing=True)
            ob=bpy.data.objects.new('Foxtail letters',curve)
            bpy.context.scene.collection.objects.link(ob)
            dg=bpy.context.evaluated_depsgraph_get()
            mesh=bpy.data.meshes.new_from_object(ob.evaluated_get(dg))
            mesh.calc_loop_triangles()
            v=[tuple(a.co) for a in mesh.vertices]
            tris=[tuple(i.vertices) for i in mesh.loop_triangles]
            cache[key]=(v,tris,max(a[0] for a in v)-min(a[0] for a in v))
            bpy.data.objects.remove(ob,do_unlink=True)
            bpy.data.meshes.remove(mesh)
        verts,faces,width=cache[key]
        a=len(p.vertices)
        p.vertices.extend(place(x*scale/width,z*scale/width) for x,z,_ in verts)
        for tri in faces:p.face([i+a for i in tri],mat)
    return text

def lettering(p,f):
    text=typesetter(p)
    for s in (-1,1):
        for axle in AXLES:
            for angle,word,size,ink in ((0.,'HIGH SIERRA',.274,f.stamp),(pi,'RADIAL G70-15',.241,f.stamp),
                            (1.52,'DOT  079     13790',.198,f.emboss),(-1.52,'TUBELESS   4 PLY',.179,f.emboss)):
                def tire(u,v):
                    rr=.278+v
                    a=angle+u/.278
                    return axle-s*rr*sin(a),s*(TRACK+.1137+.001*cos(v*46)),Z+rr*cos(a)
                text(word,size,tire,ink)
        def side(u,v):
            x=.935-s*u
            z=.623+v+.074*u
            return x,s*(flank(x,z)+.005),z
        text('Canyon',.145,side,f.bright,True)
        badge(p,lambda a,b:side(a,b-.051),.105,.028,.006,f.ruby,f.nickel,.002)
        text("V  3 2 6",.058,lambda a,b:(side(a,b-.051)[0],side(a,b-.051)[1]+.005*s,side(a,b-.051)[2]),f.ivory)
    for d in (-1,1):
        text("SIERRA  VALLEY",.147,lambda a,b:(d*2.4895,d*a,.402+b),f.rocker)
    text('C A N Y O N',.285,lambda a,b:(-2.393+.029*a*a,-a,.877+b*.58),f.champagne)
