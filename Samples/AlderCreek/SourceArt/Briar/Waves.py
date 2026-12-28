"""A loose side part. Sections run down the head in V; the tangent runs across the section."""
from math import sin,cos,exp,sqrt,pi,tau
from random import Random
import numpy as np
from mathutils import Vector
from PeopleMesh import Surface, make_object, bind_skin, material
from Coiffure import curve
from TownMaterials import tile_noise,png
from Surface import packed
from Complexion import slope,ramp

def dye(f,key,tint,seed,fringe=False):
    n=1024
    rng=np.random.default_rng(seed)
    u,t=np.meshgrid(*[np.linspace(0,1,n,dtype='f')]*2)
    turn=tile_noise(n,15,4,rng)
    a=u+.0032*turn+.0048*np.sin(9*t+11*u)
    fine=np.sin(a*566+np.sin(41*a+6*t))
    hair=tile_noise(n,213,6,rng)
    braid=tile_noise(n,88,4,rng)
    grain=tile_noise(n,394,14,rng)
    color=.947+.173*fine+.207*hair+.263*braid+.094*grain+.104*turn
    c=tint*color[...,None]*(.591+.399*ramp(.0,.408,t)+.048*t)[...,None]
    c+=ramp(.18,1,t)[...,None]*np.array([.029,.035,.043],np.float32)
    if fringe:
        width=ramp(.0,.193,np.minimum(u,1-u))
        thinning=ramp(.733,1,t)
        strand=.56+.36*hair+.219*fine+.18*braid+.064*grain
        alpha=np.clip((strand-.316-.541*(1-width)-.414*thinning)*4.1+.48,0,1)*ramp(.0,.032,t)
        c=np.dstack((c,alpha))
    paths=[f.work/('briar-'+key+'-'+k+'.png')for k in ('base','relief','rough')]
    h=.156*fine+.091*braid+.176*hair+.081*grain
    orm=np.dstack((.827+.096*turn+.058*braid,.46+.039*hair+.081*braid+.019*turn,np.zeros_like(t)))
    for path,values in zip(paths,(c,slope(h),orm)):png(path,packed(values))
    m=material('Nora '+key,'alder-creek.people.nora.material.'+key,(1,1,1),.51)
    m.use_backface_culling=False
    f.maps.apply(m,None,files=paths,mask=fringe)
    m['antFiberAnisotropy']=.761
    m['antPortraitResponse']=.831
    shader=m.node_tree.nodes['Principled BSDF']
    shader.inputs['Specular IOR Level'].default_value=.248
    return m

def anchors(pt):
    # Bind ends softly to the collar so that the resting shape is identical
    # between the baked mesh and the neutral in-game rig.
    v=min(1,max(0,(1.529-pt.z)/.127))
    v=v*v*(3-2*v)
    return {'head':1.-.72*v,'neck_01':.379*v,'spine_03':.341*v}

class Salon:
    def __init__(self,f):
        self.f=f
        self.palette=[dye(f,'sandstone',(.389,.286,.171),211),
            dye(f,'toffee',(.545,.416,.283),745),
            dye(f,'sunlit',(.718,.556,.369),158),
            dye(f,'flax',(.628,.491,.311),74,True),
            dye(f,'champagne',(.753,.615,.426),502,True)]
        self.rng=Random(776)
        self.vertices=[];self.faces=[];self.uv=[];self.slots=[];self.silk=[]

    def surface(self,rows,slot,span=1,u0=0):
        # Wrap only the opaque undercoat. Fringes retain the full alpha edge.
        v0=len(self.vertices);n=len(rows[0])
        for j,row in enumerate(rows):
            self.vertices.extend(row)
            if j==0:continue
            for k in range(n-1):
                a=v0+(j-1)*n+k
                self.faces.append((a,a+1,a+1+n,a+n));self.slots.append(slot)
                lo=u0+span*k/(n-1);hi=u0+span*(k+1)/(n-1)
                v=.003+.994*(j-1)/(len(rows)-1);w=.003+.994*j/(len(rows)-1)
                self.uv.append(((lo,v),(hi,v),(hi,w),(lo,w)))

    def undercoat(self):
        # The cap follows the existing scalp. Keep both forehead corners soft.
        skull=Surface(self.f.skin).bvh
        origin=Vector((0,-.04,1.578))
        rows=[]
        for q in np.linspace(0.,1.,38):
            row=[]
            for b in np.linspace(-pi,pi,144):
                start=np.interp(abs(b),[0,.31,.63,.82,1.16,1.5,1.84,2.28,pi],
                               [.529,.564,.503,.432,.231,.113,-.318,-.67,-.796])
                start+=.014*sin(8*b)+.008*cos(19*b)
                a=start+(pi*.5-.00071-start)*q
                g=b+.135*q*sin(b-.2)
                n=Vector((.081*cos(a)*sin(g),-.1*cos(a)*cos(g),.098*sin(a))).normalized()
                v=skull.ray_cast(origin+.216*n,-n,.196)[0]
                if v is None:v=origin+.084*n
                offset=-.00268+min(1,q*9)*(.0072+.00141*cos(13*b+2*q))
                if abs(n.x)>.82 and n.z<.13:offset-=.004
                row.append(v+n*offset)
            rows.append(row)
        self.surface(rows,0,7.2)
        # Fine irregular growth around the edges of the hairline.
        for _ in range(362):
            k=self.rng.randint(40,102);offset=self.rng.random()
            length=self.rng.randrange(6,12)
            strand=[]
            for j in range(length):
                pt=rows[j][k].lerp(rows[j][k+1],offset)
                pt+=(pt-origin).normalized()*(.0016+.0026*sin(pi*j/length))
                strand.append(pt)
            self.silk.append((strand,[.00001+.00011*sin(pi*(j+.1)/length)**.57 for j in range(length)],self.rng.randrange(3)))

    def section(self,ctrl,width,volume,slot,flow=0.,n=36,threads=3,tip=1.,sweep=0):
        # Generate an arched ribbon on an evolving radial frame. The tangent
        # and its normal stay continuous across the curves and at the part.
        path=curve(ctrl,n)
        for k in range(4):
            path=[path[0]]+[(a+c+2.*b)*.25 for a,b,c in zip(path,path[1:],path[2:])]+[path[-1]]
        rng=self.rng
        frames=[]
        phase=rng.random()*tau
        old=None
        for j,p in enumerate(path):
            t=j/n
            tangent=(path[min(n,j+1)]-path[max(j-1,0)]).normalized()
            delta=p-Vector((0,-.039,min(1.583,max(1.487,p.z-.023))))
            if p.z<1.5:delta.z=0
            outer=delta.normalized()
            if sweep!=0:
                front=Vector((sweep*.22,-1,.019))
                mix=min(1,max(0,(1.622-p.z)*9.47))
                outer=outer.lerp(front,mix).normalized()
            across=tangent.cross(outer)
            if across.length<.074:across=old.copy() if old is not None else tangent.orthogonal()
            across.normalize()
            if old is not None:
                if across.dot(old)<0:across.negate()
                across=across.lerp(old,.727)
                across=(across-tangent*across.dot(tangent)).normalized()
            old=across
            normal=across.cross(tangent).normalized()
            tilt=flow*(.4-.65*cos(5*t+phase))+.091*sin(t*15+phase)
            across=across*cos(tilt)+normal*sin(tilt)
            normal=across.cross(tangent).normalized()
            fade=(.14+.86*min(1,(t+.001)*9.)**.58)*max(.002,(1-t**(3.348*tip)))**.795
            a=width*.001*fade*(1+.085*sin(18*t+phase))
            frames.append((p,across,normal,a,volume*.001*fade))
        def point(j,k,extra=0):
            p,axis,normal,w,d=frames[j]
            t=j/n
            ridges=.107*sin(7*k+phase+4*t)+.042*cos(13*k+9*t)
            k+=.037*sin(11*t+phase)
            return p+axis*(k*w)+normal*(extra+d*(.74-1.08*k*k+ridges))
        segments=10 if width>11 else 5
        rows=[[point(j,k*2/segments-1)for k in range(segments+1)]for j in range(n+1)]
        self.surface(rows,slot,1 if slot>=3 else width/21,0 if slot>=3 else rng.random())
        for h in range(threads):
            u=rng.uniform(-1.21,1.21)
            lift=rng.uniform(.00062,.00353) if h else rng.uniform(.0028,.0064)
            freq=rng.uniform(8,16);phi=rng.uniform(0,tau)
            r=rng.uniform(.000046,.000124)
            pts=[];rs=[]
            for j in range(0,n+1,2):
                t=j/n
                pt=point(j,u+.055*sin(phi+freq*t),lift*sin(pi*t)**.56)
                pts.append(pt)
                rs.append(.000009+r*(.67+.33*sin(pi*t))*(1-t**4))
            self.silk.append((pts,rs,rng.choice((0,1,1,2,2))))

    def surface_threads(self):
        # Recover the surface of each lock in the direction away from the
        # cranium. Fill the outermost 1–3 mm with individual fibres and avoid
        # paying to rasterise strands buried in the opaque core.
        from mathutils.bvhtree import BVHTree
        rng=self.rng
        hull=BVHTree.FromPolygons(self.vertices,self.faces)
        for index,(path,rs,slot) in enumerate(self.silk):
            if len(path)<13:
                yield path,rs,slot
                continue
            deltas=[]
            for pt in path:
                x,y,z=pt
                n=Vector((x,y+.041,max(0,z-1.58))).normalized()
                q=hull.ray_cast(pt+n*.041,-n,.055)[0]
                gap=(q-pt).dot(n) if q is not None else 0
                deltas.append(max(-.001,min(.035,gap)))
            if min(deltas)>.006:continue
            for _ in range(3):
                deltas=[deltas[0]]+[(a+2*b+c)*.25 for a,b,c in zip(deltas,deltas[1:],deltas[2:])]+[deltas[-1]]
            if max(deltas)-min(deltas)>.022 and index%3:continue
            phase=rng.uniform(.0,tau)
            depth=rng.uniform(.00045,.00215)
            if index%7==0:depth+=.0019
            pts=[]
            for j,p in enumerate(path):
                n=Vector((p.x,p.y+.041,max(0,p.z-1.58))).normalized()
                t=j/(len(path)-1)
                fall=min(1.,t*6)*min(1.,(1-t)*6)
                distance=fall*(deltas[j]+depth+.0006*sin(12*t+phase))
                pts.append(p+distance*n)
            for _ in range(2):
                pts=[pts[0]]+[(.175*a+.65*b+.175*c)for a,b,c in zip(pts,pts[1:],pts[2:])]+[pts[-1]]
            if index%4==0:
                pts=[pt.lerp(base,.716)for pt,base in zip(pts,path)]
            if index%6==0:slot=0
            yield pts,rs,slot

    def finish(self):
        # Round the crown along the off-centre part. Keep both the fine fibres
        # and the larger guide sections on the same support.
        def shape(p):
            x,y,z=p*1000
            if z>1602:
                h=min(1,(z-1602)/86)
                z+=h*(4.22*exp(-((x+8)/36)**2)-11.4*exp(-((x-49)/27)**2)
                    -7.39*exp(-((x+57)/28)**2))
                x-=5.42*h
            # Pull the curtain off the eye corner. Taper the temple band back
            # towards the earring, allowing light between the wrap and the ear.
            if y<-93 and z>1590:
                # Pull the root into the scalp, and taper the arch on both
                # sides of the part. No hard lip hovering above the forehead.
                meet=exp(-((x-28)/17)**2-((z-1628)/19)**2)
                y+=4.92*meet
                z-=1.72*meet
            if x<0 and y<-66:
                x-=4.14*exp(-((z-1582)/24)**2)
            if x<-45 and z<1526 and y<-68:
                x+=3.2*exp(-((z-1485)/35)**2)
            return Vector((x,y,z))*.001
        self.vertices=[shape(v)for v in self.vertices]
        self.silk=[([shape(p)for p in path],r,i)for path,r,i in self.silk]
        self.silk=list(self.surface_threads())
        hairline(self)
        f=self.f
        obj=make_object('Hollywood waves',f.stable+'.hollywood-waves',f.export,self.vertices,self.faces,
              self.uv,self.palette,self.slots)
        obj.data.uv_layers.active.name=f.uv
        bind_skin(obj,f.rig,[anchors(v)for v in self.vertices])
        f.strokes('Combed ends',self.silk,self.palette[:3],anchors,3)
        print('Hair',len(self.vertices),'ribbon vertices and',len(self.silk),'filaments')

def style(f):
    comb=Salon(f);comb.undercoat()
    section=comb.section
    rng=comb.rng
    # The curtain behind the ears fans outward, with the ends rolling onto
    # the shoulder blades. Wide, overlapping base sections supply the mass.
    for layer in range(3):
        for k in range(19):
            a=-1.502+3.004*(k+rng.random()*.56)/18.4
            u=sin(a);b=cos(a)
            volume=layer*5.83
            h=1361+rng.uniform(-22,31)+layer*8
            t=.317*k+layer*.749
            def back(rx,ry,z,dx=0,dy=0):
                return ((rx+volume)*u+dx,-34+(ry+volume)*b+dy,z)
            guide=[(12+u*17,-61+13*b,1666-12*abs(u)),
                   back(56,63,1669+10*b,7),
                   back(77,98,1625+11*b),back(78,106,1580+7*b,2*sin(t)),
                   back(82,108,1538,5*sin(t),4*cos(t)),back(86,106,1494,-6*sin(t),-3*cos(t)),
                   back(96,111,1454,8*sin(t),7*cos(t)+9),
                   back(108,118,1411,6*sin(t),16+6*sin(t)),back(97,121,h+11,-9*sin(t),19+7*sin(t)),
                   back(78,114,h,-8*sin(t),18+9*cos(t))]
            if layer==0:section(guide,21,8,k%2,.294,42,1,1.61)
            if layer==1:section(guide,12,4.57,rng.choice((1,1,2,0)),.61,48,3)
            if layer==2:section(guide,9.62,3.3,rng.choice((3,3,4)),.603,50,7,.831)
    # Crown and left bank of the part, behind the sweeping forelock.
    for side in (-1,1):
        for layer in range(3):
            for k in range(11):
                t=(k+rng.random()*.417)/10.45
                y=-112+132*t
                dy=layer*4.5
                g=sin(t*pi)
                h=1636+37*sin(.13+pi*t*.911)
                d=(rng.random()-.5)*34
                tuck=15 if side>0 else 0
                guide=[(19-8*t,y,h-9),
                   (side*(32+10*g)+(6 if side>0 else -7),y-9+15*t,h+13+dy),
                   (side*(66+dy),y+2+7*t,h-9+dy),
                   (side*(78+dy),y+16+t*9,1609+37*g),
                   (side*(79+dy+3*g),y+33+13*t,1573+46*g),
                   (side*(76+dy),y+52+9*t+tuck,1542+26*g),
                   (side*(77+dy),y+65+6*t+tuck,1500+9*g+d),
                   (side*(86+dy),y+51+4*t+tuck,1469+d),
                   (side*(95+dy),y+59+7*t+tuck,1423+d),
                   (side*(65+dy),y+78+tuck,1385+d)]
                if layer==0:section(guide,19.5,8.6,rng.choice((0,1,1)),.43*side,42,2)
                if layer==1:section(guide,12.36,4.9,rng.choice((2,1,1,0)),.55*side,42,3)
                if layer==2 and k%3!=0:section(guide,7.7,2.97,rng.choice((3,4)),.61*side,40,5)
    front(comb)
    cascade(comb)
    parting(comb)
    comb.finish()

def cascade(comb):
    rng=comb.rng
    # These longer sections sweep diagonally across the shorter underlayers.
    for s in (-1,1):
        for j in range(13):
            q=(j+.3)/13
            angle=q*1.64
            def bend(r,d,z,k):
                return (s*r*sin(angle+k),-32+d*cos(angle+k),z)
            t=sin(18*q)
            path=[(16,-55+q*28,1659),bend(66,72,1673+9*t,.22),
                bend(81,103,1646+9*t,.15),bend(93,121,1597+12*t,.09),
                bend(95,118,1560+8*t,0),bend(86,114,1519+9*t,-.06),
                bend(96,117,1483+8*t,-.13),bend(111,127,1455+7*t,-.06),
                bend(119,137,1412+17*t,.09),bend(111,142,1377+25*t,.24),
                bend(86,136,1361+11*t,.16)]
            comb.section(path,11.9,3.12,rng.choice((3,3,4)),s*.56,48,4,1.12)

def front(comb):
    rng=comb.rng
    # Section coordinates describe the hairline envelope and the upper bank
    # separately. Offset adjacent curves along the flow to avoid parallel edges.
    for side in (-1,1):
        for layer,count in enumerate((8,7,9,7)):
            for j in range(count):
                q=(j+rng.uniform(.16,.86))/count
                u=q**1.23
                x=28.4-6*q
                d=layer*2.54+rng.uniform(-.69,.46)
                ofs=rng.uniform(-2.1,1.8)
                dy=rng.uniform(-3,3)
                shift=rng.uniform(-13,11)
                if side<0:
                    ctrl=[(x-2,-111+16*u,1616+21*u),
                        (x-6,-125+12*u-d,1625+26*u+d),
                        (5-9*q,-143+12*u-d,1626+40*q+d),
                        (-21-9*q,-149+13*q-d,1616+47*q+d),
                        (-40-12*u,-141+11*q-d,1601+46*q+d),
                        (-54-16*q,-122+12*q-d,1586+44*q+d),
                        (-62-21*q-d,-99+13*q,1563+37*q+ofs),
                        (-70-18*q-d,-87+12*q,1547+28*q+dy),
                        (-80-12*q-d,-90+14*q,1522+23*q+ofs),
                        (-80-14*q-d,-109+16*q,1501+23*q+dy),
                        (-68-25*q-d,-108+18*q,1474+18*q+shift*.41),
                        (-77-27*q-d,-89+18*q,1449+14*q+shift*.62),
                        (-94-21*q-d,-96+13*q,1418+shift*.75),
                        (-87-21*q,-121+21*q,1397+shift),
                        (-69-23*q,-136+15*q,1384+shift),
                        (-53-31*q,-137+15*q,1361+shift)]
                else:
                    ctrl=[(x+2,-111+12*u,1615+26*u),
                        (39+8*u,-121+16*u-d,1632+26*u+d),
                        (54+8*q,-108+11*q-d,1621+33*q+d),
                        (66+8*q+d,-84+9*q,1597+31*q),
                        (70+14*q+d,-65+15*q,1576+24*q),
                        (71+15*q+d,-38+16*q,1570+18*q),
                        (68+15*q+d,-23+14*q,1555+14*q),
                        (74+14*q+d,-20+12*q,1529+15*q),
                        (78+15*q+d,-36+21*q,1497+12*q+shift*.44),
                        (68+24*q+d,-56+23*q,1467+15*q+shift*.55),
                        (80+23*q+d,-43+18*q,1433+15*q+shift*.8),
                        (99+18*q+d,-36+19*q,1408+shift),
                        (103+16*q,-61+16*q,1382+shift),
                        (90+16*q,-87+19*q,1369+shift)]
                ctrl=[(a+ofs*sin(i*.69),b+dy*cos(i*.82),c+ofs*sin(i*1.218))for i,(a,b,c) in enumerate(ctrl)]
                # The shorter wisps follow the same scalp coordinates, then
                # become free as they leave the temple.
                if layer==3 and j%3==0:ctrl=ctrl[:rng.randrange(9,len(ctrl)-1)]
                if layer==0:width,depth,slot,threads=14.8,4.76,0 if j%4==0 else 1,1
                if layer==1:width,depth,slot,threads=8.65,3.89,rng.choice((1,1,2,2)),3
                if layer==2:width,depth,slot,threads=6.21,2.02,rng.choice((3,3,4)),5
                if layer==3:width,depth,slot,threads=rng.uniform(1.6,4.9),1.52,rng.choice((3,4)),7
                comb.section(ctrl,width,depth,slot,rng.uniform(-.55,.67),66,threads,
                             rng.uniform(.834,1.239),-1 if side<0 else 0)
    # Along the part, overlap narrow wisps at alternating root depths.
    for i in range(17):
        q=i/16
        path=[(26,-114,1624),(29,-122+q*8,1629+11*q),(38,-125+q*4,1636+18*q),
            (53,-116,1632+17*q),(69,-97+q*6,1613+19*q),(78,-78+q*6,1599+24*q),
            (78+8*q,-49,1582+14*q)]
        comb.section(path,3.86,1.7,3 if i%3 else 4,.37,33,3,.93,1)
    # Flyaway baby hairs stay attached at the part and taper across the forehead.
    for j in range(22):
        q=rng.random()
        x=31-82*q
        y=-126+16.9*(x/51)**2
        z=1624+7*sin(pi*q)-14*q**5
        comb.section([(x,y+11,z-5),(x-3,y,z+1),(x-11,y-3,z+9),(x-22,y+4,z+19)],
                   4.32,1.91,3,rng.random(),18,3,1,-1)
    # One low sweeping forelock, layered into the silhouette without a straight
    # outline at the part. The end is clear of the lower eyelid.
    for j in range(17):
        q=j/16
        guide=[(26,-116,1621+9*q),(14,-135,1624+10*q),(-1,-151,1618+14*q),
             (-25,-156,1608+16*q),(-43-4*q,-144,1597+11*q),(-55-4*q,-125,1584+11*q),
             (-58-9*q,-112,1560+9*q),(-64-5*q,-114,1543+5*q),
             (-74-8*q,-123,1521+7*q),(-74-9*q,-119,1502+9*q),
             (-65-4*q,-104,1485+7*q),(-60-6*q,-97,1464+9*q)]
        p=[(x+rng.uniform(-1.,1.6),y+rng.uniform(-2,2),z+rng.uniform(-1,2))for x,y,z in guide]
        comb.section(p,3.79,1.12,3 if j%3 else 4,.733,52,6,.87,-1)
    for j in range(7):
        q=j/6
        comb.section([(51,-103,1633),(63,-97,1603+17*q),(65+3*q,-79,1583),
           (64+3*q,-82,1558),(68+q,-71,1534),(67,-69,1522+13*q)],1.88,.91,3,.22,30,5,.73,1)

def parting(comb):
    rng=comb.rng
    # Interleaved V-shaped follicles and irregular crossover hairs. Use a
    # shallower angle close to the part and finer tips towards the temple.
    scalp=Surface(comb.f.skin)
    for side in (-1,1):
        for j in range(143):
            q=rng.random()
            x=26+side*(.3+.69*q+2*q*q)
            y=-121+28*q
            z=1621+33*q
            if side<0:
                path=[(x,y+4,z-2),(x-4,y-5,z+8),(x-15,y-13,z+12),
                  (x-27,y-24,z+8),(x-53,y-29,z+3),(x-79,y-10,z-17)]
            else:
                path=[(x,y+4,z-3),(x+2,y-2,z+4),(x+12,y-3,z+12),
                    (x+22,y+2,z+11),(x+37,y+18,z+1),(x+44,y+34,z-18)]
            path=curve([(a+rng.uniform(-1.7,1.7),b+rng.uniform(-2.4,2.4),c+rng.uniform(-2.3,2.3))
                        for a,b,c in path],16)
            r=rng.uniform(.000087,.000164)
            comb.silk.append((path,[.000018+r*sin(t*pi)**.6 for t in np.linspace(.01,.99,17)],
                              rng.choice((0,1,1,2))))
    # Fine down near both temples breaks up the geometric boundary with the skin.
    for sign in (-1,1):
        for j in range(103):
            q=rng.random()
            x=sign*(.045+.016*q)
            z=1.614-.022*q
            try:root=scalp.front(x,z,0)
            except ValueError:continue
            path=curve([tuple(root*1000),(sign*(48+11*q),-117+13*q,1617-23*q),
                (sign*(58+9*q),-106+13*q,1612-27*q),(sign*(64+7*q),-92+12*q,1595-23*q),
                (sign*(69+6*q),-74+13*q,1576-18*q)],14)
            comb.silk.append((path,[.000008+.000095*sin(t*pi)**.7 for t in np.linspace(.01,.99,15)],j%3))

def hairline(comb):
    # Detect the boundary on the sculpt itself, including the overhang of the
    # forelock. Start each individual root on skin and comb it into the section.
    from mathutils.bvhtree import BVHTree
    scalp=Surface(comb.f.skin)
    hull=BVHTree.FromPolygons(comb.vertices,[face for face,k in zip(comb.faces,comb.slots)if k<=2])
    rng=Random(221)
    def front(x,z):
        hit=hull.ray_cast(Vector((x,-.31,z)),Vector((0,1,0)),.238)[0]
        return hit.y if hit is not None else None
    places=[]
    for x in np.linspace(-.044,.057,175):
        try:
            for z in np.arange(1.64,1.583,-.0005):
                pt=scalp.front(x,z,0)
                y=front(x,z)
                if y is None or pt.y<=y:
                    places.append((x,z))
                    break
        except ValueError:continue
    xx=[pt[0]for pt in places]
    zz=[pt[1]for pt in places]
    for j in range(706):
        x=rng.uniform(-.0395,.055)
        sign=1 if x>.0257+rng.uniform(-.0022,.0022) else -1
        z=np.interp(x,xx,zz)+rng.uniform(-.0034,.0016)
        root=scalp.front(x,z,0)
        sy=front(x,z+.004)
        if sy is None:continue
        dx=sign*rng.uniform(.004,.016)
        dz=rng.uniform(.0065,.0141)+(.004 if abs(x-.025)<.007 else 0)
        dx*=1-min(.66,abs(x-.027)*9)
        bow=rng.uniform(.001,.0041)
        stagger=rng.uniform(-.0022,.0012)
        pts=[]
        for t in np.linspace(0,1,10):
            xi=x+t*dx
            zi=z+dz*t+sin(pi*t)*.0031
            h=front(xi,zi)
            if h is None:h=sy
            q=min(1.,t*2.41)
            v=root.y+(h-root.y)*q*q*(3.-2*q)+.00024-bow*sin(pi*t)+stagger*t*t
            pts.append(Vector((xi,v,zi)))
        # Keep the back of the wisp inside the existing mass.
        for _ in (0,1):pts=pts[:1]+[(a+2*b+c)*.25 for a,b,c in zip(pts,pts[1:],pts[2:])]+pts[-1:]
        width=rng.uniform(.000059,.000132)
        comb.silk.append((pts,[width*(.08+.92*sin(t*pi)**.61)for t in np.linspace(.02,.99,len(pts))],
                         rng.choice((0,0,0,1,1,2))))
