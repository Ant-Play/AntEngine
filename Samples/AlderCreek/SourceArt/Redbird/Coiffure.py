"""Nora's salon set. Continuous sweep guides, sculpted ribbons and loose tapered fibres."""
from math import cos,sin,tau,pi,exp,sqrt
from random import Random
from mathutils import Vector
import numpy as np
from PeopleMesh import make_object,bind_skin
from Complexion import put,slope,ramp
from TownMaterials import tile_noise

def colorway(f,name,tint,seed):
    n=1024
    rng=np.random.default_rng(seed)
    x,y=np.meshgrid(np.arange(n,dtype='f')/n,np.arange(n,dtype='f')/n)
    drift=tile_noise(n,21,4,rng)
    t=x+.0053*drift+.0071*np.sin(37*x+5*y)
    grain=.46*np.sin(348*t)+.26*np.cos(143*t)+.39*np.cos(672*t+.87*np.sin(126*t))
    light=tile_noise(n,123,5,rng)
    fibres=.92+.416*grain+.287*light+.096*drift
    root=.571+.429*ramp(.0,.321,y)
    tint=np.array(tint,np.float32)
    color=fibres[...,None]*tint*root[...,None]
    orm=np.dstack((np.clip(.886+.129*grain,.672,1),.425-.055*grain+.079*light,np.zeros_like(x)))
    mat=put(f,name,color,slope(.341*grain+.143*light),orm)
    mat['antFiberAnisotropy']=.817
    mat['antPortraitResponse']=.901
    mat.node_tree.nodes['Principled BSDF'].inputs['Specular IOR Level'].default_value=.349
    return mat

def curve(ctrl,n=40):
    control=[Vector(p)*.001 for p in ctrl]
    scale=len(control)-1
    out=[]
    for j in range(n+1):
        t=j/n*scale
        k=min(scale-1,int(t));t-=k
        a,b,c,d=[control[max(0,min(k+s,scale))]for s in (-1,0,1,2)]
        out.append(b+.5*(t*(c-a)+(2*a-5*b+4*c-d)*t*t+(3*b-a-3*c+d)*t*t*t))
    return out


class Comb:
    def __init__(self,f):
        self.actor=f
        self.materials=[colorway(f,'butterscotch',(.671,.497,.303),47),
            colorway(f,'wheat',(.836,.688,.465),82),
            colorway(f,'honey',(.508,.352,.204),65),
            colorway(f,'shadow-gold',(.479,.336,.209),37)]
        self.rng=Random(815)
        self.v=[];self.faces=[];self.uv=[];self.slots=[]
        self.lines=[]
    def ring(self,rows,slot):
        v0=len(self.v);n=len(rows[0])
        for j,row in enumerate(rows):
            self.v.extend(row)
            if not j:continue
            for i in range(n):
                a=v0+(j-1)*n+i;b=v0+(j-1)*n+(i+1)%n
                self.faces.append((a,b,b+n,a+n));self.slots.append(slot)
                hi=j/(len(rows)-1);lo=(j-1)/(len(rows)-1)
                self.uv.append(((i/n,lo),((i+1)/n,lo),((i+1)/n,hi),(i/n,hi)))
    def cap(self):
        # Fit the actual scalp from its exterior, recess the first row, then
        # grow the roots along the surface so the temple never becomes a hard band.
        from PeopleMesh import Surface
        scalp=Surface(self.actor.skin).bvh
        origin=Vector((0,-.039,1.582))
        def root(v):
            t=abs((v+pi)%tau-pi)
            return float(np.interp(t,[0,.34,.64,.89,1.15,1.37,1.62,1.96,2.48,pi],
                [.591,.603,.57,.426,.3,.146,.073,-.527,-.863,-.933]))+.019*sin(9*v)+.009*sin(22*v)
        def point(t,q,extra=0):
            v=t+.623*q*sin(t+.2)
            a=root(t)+(pi*.5-root(t)-.001)*q
            direction=Vector((.078*sin(v)*cos(a),-.099*cos(v)*cos(a),.101*sin(a))).normalized()
            location=scalp.ray_cast(origin+direction*.216,-direction,.196)[0]
            if location is None:location=origin+direction*.083
            gain=min(1,q*7)
            thick=-.0026+gain*(.008+.0013*cos(29*v+3*a)+.0023*cos(11*v))
            if abs(direction.x)>.81 and direction.z<.185:thick-=.005
            return location+direction*(thick+extra)
        widths=160
        rows=[[point(i*tau/widths,q) for i in range(widths)]for q in np.linspace(0,1,50)]
        first=len(self.faces)
        self.ring(rows,3)
        for j in range(first,len(self.faces)):
            self.uv[j]=[(x*5,y)for x,y in self.uv[j]]
        # Soft staggered hairline: small groups share a growth direction,
        # but differ in root height, length, curvature, taper and dye.
        for j in range(135):
            t=self.rng.uniform(-1.55,1.55)
            start=point(t,.005,.0012)
            t1=t+.13*sin(t-.29)
            end=point(t1,.311,.007)
            for k in range(5):
                a=t+self.rng.uniform(-.024,.024)
                path=[]
                for q in np.linspace(0,1,12):
                    b=a+.155*sin(t-.23)*q+.008*sin(j+6*q)
                    pt=point(b,q*.294+.016,.0014+.0044*sin(pi*q))
                    path.append(pt)
                self.lines.append((path,[.000022+.000126*sin(pi*v)**.71 for v in np.linspace(.014,.986,12)],
                                  self.rng.choice((0,2,2,3,3))))
        for sign in (-1,1):
            for j in range(7):
                c=.36+j*.127
                seed=point(sign*c,.042,.0007)
                ctrl=[tuple(seed*1000),
                    (sign*(36+4.6*j),-116+3.2*j,1647-3.8*j),
                    (sign*(62+2.2*j),-101+3.86*j,1641-3.38*j),
                    (sign*(78+1.31*j),-54+2.83*j,1615-1.75*j),
                    (sign*(74+.92*j),-16+3.51*j,1584-2.25*j),
                    (sign*(68+.45*j),24,1547-2*j),(sign*40,54,1519)]
                self.lock(ctrl,8.6,4.9,[2,3,2,0,1,2,3][j],(sign,-1,.3),13,36,.6*sign)

    def lock(self,ctrl,width,depth,slot,orient=(0,-1,0),hairs=20,n=42,twist=.32):
        n=max(20,2*round(n*.402))
        path=curve(ctrl,n)
        rows=[];frames=[]
        outward=Vector(orient).normalized()
        ribs=18 if width>=8 else 11
        seed=self.rng.uniform(0,tau)
        for i,pt in enumerate(path):
            t=i/n
            tangent=(path[min(n,i+1)]-path[max(0,i-1)]).normalized()
            normal=outward-tangent*outward.dot(tangent)
            if normal.length<.03:normal=tangent.orthogonal()
            outward=normal.normalized()
            across=tangent.cross(outward).normalized()
            turn=twist*(t-.19)+.087*sin(8*t+seed)
            w=across*cos(turn)+outward*sin(turn)
            d=w.cross(tangent).normalized()
            taper=(.034+.966*sin(pi*t)**.57)*(1-.989*t**5)
            side=width*taper*.001
            thick=depth*taper*.001
            frames.append((pt,w,d,side,thick))
            row=[]
            for j in range(ribs):
                a=tau*j/ribs
                factor=1+.117*cos(5*a+seed+2*t)+.064*sin(13*t+seed)+.061*sin(11*a+1.38*t)
                row.append(pt+w*(sin(a)*side)+d*(cos(a)*thick*factor))
            rows.append(row)
        self.ring(rows,slot)
        # Loose strands vary in placement and taper on the outward half.
        for j in range(hairs+3):
            a=self.rng.uniform(-1.659,1.659)
            lift=self.rng.uniform(.00047,.0028) if j%7 else self.rng.uniform(.0025,.00537)
            wave=self.rng.uniform(.025,.119)
            phase=self.rng.uniform(0,tau)
            points=[];radii=[]
            radius=self.rng.uniform(.000052,.000132)
            for k in range(0,n+1,2):
                pt,w,d,side,thick=frames[k]
                t=k/n;phi=a+wave*sin(5*t+phase)
                points.append(pt+w*(sin(phi)*side)+d*(cos(phi)*thick+lift*sin(pi*t)**.8))
                radii.append(.000012+radius*(.46+.54*sin(pi*t))*(1-t**6))
            self.lines.append((points,radii,self.rng.choice([slot,slot,slot,0,1,2])))
    def visible_fibres(self):
        # Cull fibres fully buried inside the guide geometry in bind space.
        # Visibility depends on the sculpted cap, never on a viewing direction.
        from mathutils.bvhtree import BVHTree
        hull=BVHTree.FromPolygons(self.v,self.faces)
        for path,radii,material in self.lines:
            exposed=False
            for j in range(1,len(path),3):
                q=path[j]
                pos,n,_,d=hull.find_nearest(q,.009)
                if pos is None or d<.00056 or (q-pos).dot(n)>0:
                    exposed=True
                    break
            if not exposed:continue
            # Remove near-collinear samples while retaining silhouettes and
            # radius changes at the ends of the finer wisps.
            keep=[0]
            for k in range(1,len(path)-1):
                delta=path[k+1]-path[keep[-1]]
                pt=path[k]-path[keep[-1]]
                error=delta.cross(pt).length/max(delta.length,1e-6)
                if error>.00029 or abs(radii[k]-radii[keep[-1]])>.000054 or k-keep[-1]>=3:
                    keep.append(k)
            keep.append(len(path)-1)
            yield ([path[k] for k in keep],[radii[k] for k in keep],material)
    def finish(self):
        person=self.actor
        obj=make_object('Side parted waves',person.stable+'.salon',person.export,self.v,
                        self.faces,self.uv,self.materials,self.slots)
        obj.data.uv_layers.active.name=person.uv
        bind_skin(obj,person.rig,[{'head':1}]*len(self.v))
        person.strokes('Spun blonde',list(self.visible_fibres()),self.materials,'head',4)


def style(f):
    c=Comb(f)
    c.cap()
    # The part is offset over the right brow, with alternating raised sections.
    for j in range(7):
        r=j/6
        c.lock([(22+j,-114+3*j,1632+2*j),(8+4*j,-136+4*j,1657+3.9*j),
            (-29+4*j,-136+5*j,1648+5.8*j),(-59+3*j,-111+3*j,1627+6*j),
            (-74-1.5*j,-68,1592+6*j),(-72-1.3*j,-22,1579+7*j),(-43,26,1552+6*j)],
            14-2*r,7+2*r,[0,1,0,2,0,1,2][j],(0,-.98,.29),26,42,.47)
    for j in range(6):
        c.lock([(19+2*j,-111+4*j,1633+2*j),(46+1.7*j,-117+7*j,1644+6*j),
            (68+j,-92+5*j,1623+5*j),(76+1.4*j,-63+2*j,1591+6*j),
            (75,-19,1569+8*j),(47,32,1556+9*j)],12,7,[0,1,2,0,0,1][j],(1,-1,.4),22,40,-.32)
    # Unbroken crown and nape connect the temple waves to a rolled low chignon.
    for j in range(-7,8):
        u=j/7;x=70*u
        c.lock([(x*.58,-89,1669-14*u*u),(x,-44,1696-43*u*u),
            (x*1.085,2,1682-42*u*u),(x*.968,42,1647-41*u*u),
            (x*.87,58,1597-37*u*u),(x*.74,46,1544-21*u*u),
            (x*.42,43,1518-14*u*u)],12,8,[0,2,0,1,0,0,2][(j+7)%7],(u,.28,1),14,40,.15*u)
    for s in (-1,1):
        for j in range(5):
            c.lock([(s*68,-60+4*j,1617),(s*(77+1.4*j),-29+6*j,1588),
                    (s*(79-2*j),2+5*j,1554),(s*(68-j),24+5*j,1515),
                    (s*(31-j),43+6*j,1495),(s*13,76,1503)],
                    11,8,[1,0,0,2,0][j],(s,0,.1),13,36,s*.74)
    for j in range(12):
        a=j*tau/12
        knots=[]
        for k in range(7):
            t=k/6
            r=17+46*sin(pi*t)**.65
            v=a+1.79*t
            knots.append((r*cos(v),35+68*t,1528+.71*r*sin(v)))
        c.lock(knots,15,9,[1,0,2,0][j%4],(cos(a),.41,sin(a)),12,36,1.16)
    for s in (-1,1):
        for j in range(3):
            # Keep the face clear, leaving two irregular, tapered tendrils.
            c.lock([(s*55,-105+4*j,1632+8*j),(s*(69+j),-102,1608),
                    (s*(74+j),-86+2*j,1578),(s*(69+j),-85,1549),
                    (s*(72+j),-85,1525),(s*65,-78,1503+7*j)],
                    4.7-1.54*j,3.3-.95*j,[0,1,0][j],(s,-1,0),12,38,-s*.86)
    # S locks break up the outline, with volume behind the ear and a fine end.
    for j in range(6):
        c.lock([(18+j,-125,1643),(2,-145+j,1659+j*4),
                (-38,-143+j,1647+j*3),(-64-j,-119+1.4*j,1615+j*2),
                (-74-j*.6,-95+2*j,1582),(-70-j,-89+j*2,1556),
                (-67-j,-99+j*2,1535),(-72-.7*j,-102+j*2,1512),(-63-j,-95,1491+j)],
                7.4-j*.52,3.6,[0,1,2,0,1,2][j],(0,-1,.24),17,60,-.68)
    for j in range(11):
        u=j/10
        c.lock([(-29+4*j,-104,1662),(-68+13*j,-59,1666+17*sin(u*pi)),
                (-70+14*j,-10,1674+17*sin(u*pi)),(-69+14*j,26,1652+14*sin(u*pi)),
                (-62+12*j,57,1616),(-40+8*j,61,1544),(-18+4*j,71,1509)],
                10,5.5,[2,1,0,3][j%4],(u-.5,.3,1),14,36,-.38+u*.7)
    # Comb out the transition from temples to knot, using one continuous fall
    # on each side, then stagger the edges over it in finer groups.
    for s in (-1,1):
        for j in range(19):
            q=j/18
            c.lock([(s*(46-16*q),-99+18*q,1634+26*q),
                (s*(73-14*q),-71+10*q,1610+51*q),
                (s*(81-7*q),-37+14*q,1588+60*q),
                (s*(81-8*q),-2+16*q,1564+69*q),
                (s*(69-5*q),29+8*q,1530+59*q),
                (s*(45-5*q),49+8*q,1510+39*q),(s*13,68,1511+21*q)],
                6.31,3.41,[2,0,0,3,1,0,2][j%7],(s,0,.24),6,37,-.55*s)
        for j in range(13):
            q=j/12
            c.lock([(s*(31-11*q),-115,1633+6*q),
                (s*(64-25*q),-104,1624+38*q),
                (s*(81-22*q),-53,1602+65*q),
                (s*(81-17*q),-15,1584+84*q),
                (s*(75-19*q),13,1567+87*q),
                (s*(62-26*q),42,1550+77*q),
                (s*25,63,1521+31*q)],
                4.23,2.33,[1,0,1,2,0][j%5],(s,-.31,.14),5,43,.42*s)
    # Narrower waves bridge the large sections at the part. Their compact
    # UV footprints preserve directionality under mip filtering.
    for j in range(15):
        r=j/14
        c.lock([(23+j*.36,-116,1631+6*r),(12,-135+4*r,1649+21*r),
            (-16,-147+8*r,1648+22*r),(-45-r*1.4,-132+11*r,1635+27*r),
            (-66-8*r,-111+16*r,1609+25*r),(-76-9*r,-75+14*r,1571+38*r),
            (-72-r*8,-23,1567+41*r),(-49,24,1535+44*r)],
            2.72+1.11*r,1.81+1.121*r,[2,0,1,2,0][j%5],(0,-1,.42),9,49,-.53)
    for sign in (-1,1):
        for j in range(9):
            q=j/8
            c.lock([(sign*(36-13*q),-115,1624+11*q),(sign*57,-115+10*q,1621+16*q),
                (sign*(72+5*q),-94,1586+22*q),(sign*(78+3*q),-65,1578+17*q),
                (sign*(83+2*q),-27,1578+18*q),(sign*77,8,1552+22*q),
                (sign*46,51,1501+22*q)],2.71,1.98,[0,1,2][j%3],(sign,-.61,.33),7,40,.44)
    for j in range(7):
        # Low inner lift under the high wave, from the same root line.
        c.lock([(20,-117,1628),(8,-122-j,1634+1.8*j),
                (-12,-129-j,1638+2.31*j),(-44,-117,1622+2.13*j),(-61,-94,1596+3.91*j),
                (-69,-63,1581+3.05*j)],4.96,3.45,[3,2,2,0,3,1,0][j],(0,-1,.4),6,34,-.196)
    # Wisps emerging at the roots break the hard elevation change where
    # the waved sections overlap. Feather both edges of the off-centre part.
    for side in (-1,1):
        for j in range(76):
            v=(j+.5)/76
            a=19+side*(7+17*v)+c.rng.uniform(-1,1)
            b=side*(38+21*v)
            ctrl=[(a,-118+11*v,1628-11*v),(a+side*3,-124+10*v,1636-13*v),
                  (b,-131+18*v,1646-16*v),(side*(63+4*v),-107+18*v,1622-11*v),
                  (side*(75+6*v),-76+11*v,1598-17*v)]
            for i in range(3):
                line=curve([(x+c.rng.uniform(-.92,.92),y+c.rng.uniform(-2.27,2.27),z+c.rng.uniform(-1.5,1.5))
                            for x,y,z in ctrl],16)
                c.lines.append((line,[.000024+.000139*sin(t*pi)**.66 for t in np.linspace(.01,.99,17)],c.rng.choice([2,2,0,1,3])))
    c.finish()
    # Small pearl drops with a metal rim. The ears stay visible in profile.
    gold=f.paint('Champagne vermeil',(.602,.347,.114),.237)
    gold.node_tree.nodes['Principled BSDF'].inputs['Metallic'].default_value=.917
    pearl=f.paint('Shell pearl',(.842,.787,.651),.234)
    pearl.node_tree.nodes['Principled BSDF'].inputs['Coat Weight'].default_value=.711
    drops=[]
    for s in (-1,1):
        drops.append(([Vector((s*.070,-.054,1.526)),Vector((s*.072,-.061,1.52)),Vector((s*.073,-.061,1.512))],
                      [.0016,.00125,.00102],0))
        for z,r,k in ((1.519,.0037,0),(1.508,.0067,1)):
            path=[Vector((s*.073,-.061,z-r*cos(pi*j/12))) for j in range(13)]
            drops.append((path,[r*max(.02,sin(pi*j/12))for j in range(13)],k))
    f.strokes('Pearl drops',drops,[gold,pearl],'head',20)
