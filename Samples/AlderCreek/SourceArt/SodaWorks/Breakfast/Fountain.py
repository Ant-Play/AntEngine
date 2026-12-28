"""Hand-piped malt, a fluted footed soda glass, and a glass cover on the pastry stand."""
from math import sin, cos, pi, tau, sqrt, exp
from random import Random
from mathutils import Vector
from CoachSurface import samples, arc


def flint(f):
    mat=f.palette.plain('Redbird pressed flint',(.342,.425,.391),.101,.034,double=True)
    mat['antThinGlass']=True
    mat.node_tree.nodes['Principled BSDF'].inputs['Alpha'].default_value=.114
    mat.diffuse_color=(.342,.425,.391,.114)
    return mat


def cloche(p,f):
    # The bell fits inside the stand lip. The seat and finial are separate metalwork.
    glass=flint(f)
    x,y=3.16,2.07
    base=1.389
    p.turned((x,y,base),[(.186,-.002),(.19,.001),(.191,.004),(.189,.007),
             (.186,.008),(.184,.007),(.184,.001)],f.steel,72)
    p.sheet(arc(72),samples(0,pi*.5-.055,16),lambda u,v:(
            x+.183*cos(v)*cos(u),y+.183*cos(v)*sin(u),base+.112+.081*sin(v)),
            (-1,0,1),glass)
    p.sheet(arc(72),[0,.012,.099,.112],lambda u,h:(
            x+.183*cos(u),y+.183*sin(u),base+h),(-1,0,0),glass)
    p.turned((x,y,base+.192),[(.033,0),(.035,.002),(.033,.005),(.016,.009),
             (.012,.016),(.012,.022),(.021,.026),(.023,.031),(.021,.037),
             (.014,.04)],f.chrome,36)
    p.sweep([(x+.184*cos(u),y+.184*sin(u),base+.012)for u in arc(72)],.0015,glass,8)


def shake(p,f):
    rng=Random(281)
    glass=flint(f)
    from Pastry import sweet
    malt,cream,straw=sweet(f)
    cherry=f.plain('Black cherry syrup',(.23,.004,.008),.195)
    stalk=f.plain('Dried cherry stem',(.09,.041,.011),.54)
    crumb=f.plain('Biscuit crumb',(.362,.148,.062),.77)
    coaster=f.plain('Blotting board',(.48,.391,.278),.83)
    start=len(p.vertices)
    p.turned((0,0,0),[(.061,.0001),(.063,.001),(.063,.0028),(.062,.0032)],coaster,48)
    p.turned((0,0,0),[(.037,.003),(.043,.004),(.044,.006),(.043,.009),(.036,.011),
            (.021,.014),(.016,.019),(.016,.023),(.019,.027),(.023,.031)],glass,56)
    profile=[(.022,.028),(.029,.038),(.035,.06),(.039,.107),(.046,.168),
             (.049,.182),(.051,.188),(.049,.191),(.047,.191)]
    def wall(u,s):
        r,h=profile[s]
        r+=.00116*cos(14*u) if 0<s<5 else 0.
        return (r*cos(u),r*sin(u),h)
    p.sheet(arc(84),range(len(profile)),wall,(-1,0,0),glass)
    begin=len(p.styles)
    p.turned((0,0,0),[(.018,.033),(.026,.041),(.032,.061),(.036,.107),(.043,.168),(.046,.181),
             (.046,.187),(.043,.191),(.032,.196)],malt,56)
    for j in range(begin,len(p.styles)):
        k,smooth,uv=p.styles[j]
        if uv:
            p.styles[j]=(k,smooth,[(a,b*5.2)for a,b in uv])
    for j in range(14):
        u=j*tau/14
        p.sweep([wall(u,i) for i in range(1,6)],.00091,glass,7)
    p.sweep([(.049*cos(a),.049*sin(a),.19) for a in arc(64)],.00163,glass,9)
    # Ridged star nozzle wound around a gradually rising, closing spiral.
    def centre(t):
        r=.034*(1-t)**.705*(1+.069*cos(24*t)+.027*sin(46*t))
        return Vector((r*cos(tau*3.65*t),r*sin(tau*3.65*t),.192+.058*t+.014*t**17))
    rows=[]
    for t in samples(0,.9999,163):
        c=centre(t)
        tangent=(centre(min(t+.001,1))-centre(max(t-.001,0))).normalized()
        right=Vector((cos(tau*3.65*t),sin(tau*3.65*t),.0))
        up=tangent.cross(right).normalized()
        side=up.cross(tangent).normalized()
        row=[]
        for a in arc(24)[:-1]:
            r=.0145*(1-.205*t)*(1+.11*cos(8*a+5*t)+.094*sin(3*a+31*t)+.026*sin(11*a-55*t))*(1-.961*t**26)
            row.append(tuple(c+(side*cos(a)+up*sin(a))*r))
        rows.append(row)
    p.skin(rows,cream,.12)
    p.turned((0,0,.192),[(.029,0),(.026,.02),(.017,.035),(.005,.047)],cream,36)
    for j in range(253):
        k=rng.randrange(23,155)
        point=rows[k][rng.randrange(0,24)]
        r=rng.uniform(.00024,.00135)
        p.oval(point,(r,r*.78,r*.813),crumb,3,6)
    # Paper straw with a true continuous spiral wrap and an open bore.
    c=Vector((.021,-.029,.139))
    axis=Vector((.28,-.139,.951)).normalized()
    across=axis.orthogonal().normalized()
    side=axis.cross(across)
    def straw_point(a,t):
        return tuple(c+axis*(.166*t)+.00405*(across*cos(a)+side*sin(a)))
    p.sheet(arc(24),[0,1],straw_point,tuple(-across),straw)
    p.roll(c,axis,[(.166,.0041),(.166,.0035),(.154,.0035)],f.bone,24)
    p.roll(c,axis,[(.154,.0035),(.155,.0035)],f.black,20,True)
    def berry(a,b):
        r=.0123*cos(b)*(1+.039*cos(2*a))
        return (-.016+r*cos(a),.008+r*sin(a),.245+.0117*sin(b)-.003*exp(-((b-1.56)/.22)**2))
    p.sheet(arc(28),samples(-1.57,1.57,16),berry,(-1,0,0),cherry)
    p.sweep([(-.016-.011*t,.008+.014*t*t,.253+.033*t-.005*t*t) for t in samples(0,1,13)],.00074,stalk,7)
    p.pose(start,2.789,3.527,1.117,-.42)
