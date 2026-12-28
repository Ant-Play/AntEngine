"""Waist-length espresso hair. A low twist covers a full curtain of fine, tapered sections."""
from random import Random
from math import cos,sin,tau,exp,pi,sqrt
from mathutils import Vector
import numpy as np
from Waves import Salon,dye
from PeopleMesh import make_object,bind_skin,Surface
from Coiffure import curve

def weights(v):
    # The ends rest on the back. Continue the shoulder blend onto the lower
    # spine instead of translating the entire curtain with the skull.
    t=min(1,max(0,(1.535-v.z)/.157))
    s=min(1,max(0,(1.359-v.z)/.228))
    t=t*t*(3-2*t);s=s*s*(3-2*s)
    return {'head':1-.944*t,'neck_01':.183*t*(1-s),
            'spine_03':.761*t*(1-.71*s),'spine_02':t*s*(.183+.761*.71)}

class Coffee(Salon):
    def __init__(self,f):
        self.f=f
        self.rng=Random(77144)
        self.vertices=[];self.faces=[];self.uv=[];self.slots=[];self.silk=[]
        self.palette=[dye(f,'roast',(.107,.073,.066),36),
            dye(f,'chestnut',(.209,.132,.111),79),
            dye(f,'cocoa',(.268,.173,.145),94),
            dye(f,'gossamer',(.213,.124,.096),149,True),
            dye(f,'caramel',(.307,.211,.161),377,True)]
        for m in self.palette:
            m['antPortraitResponse']=.966
            m['antFiberAnisotropy']=.828
            m.node_tree.nodes['Principled BSDF'].inputs['Specular IOR Level'].default_value=.168

    def shoulder(self):
        # Use broad base sections to avoid alpha overdraw inside the curtain.
        # Heights and side drift vary across the width of the cut.
        rng=self.rng
        for j in range(3):
            count=(16,20,13)[j]
            for k in range(count):
                q=(k+.31+rng.uniform(0,.49))/count
                a=1.538*(2*q-1)
                x=sin(a);y=cos(a)
                d=j*5.16
                low=1064+77*x*x+rng.uniform(-26,32)+j*7
                phase=4.21*q+8.77*j
                def g(rx,ry,z,offset=0.,back=0.):
                    return ((rx+d)*x+offset,-35+(ry+d)*y+back,z)
                sweep=3.4*sin(phase)
                path=[(x*17,-27,1662),g(43,44,1675),g(56,74,1641,0,14),g(63,87,1602,0,23),
                    g(66,89,1561,0,19),g(74,93,1514,0,29),g(78,84,1474,sweep,45),
                    g(82,65,1431,0,81),g(95,39,1396,6,113),g(112,32,1352,9,133),
                    g(125,33,1297,14+sweep,148),g(122,42,1238,8,146),
                    g(111,48,1180,-7,134),g(102,43,low+24,-23+sweep,129),
                    g(84,40,low,-29+2*sweep,143)]
                if j==0:self.section(path,17.37,4.6,0,.24,56,1,1.656)
                elif j==1:self.section(path,12.43,3.77,rng.choice((0,1,1,2)),.284,60,3,1.17)
                else:self.section(path,8.2,2.38,rng.choice((3,3,4)),.278,58,4,1.417)

    def swept(self):
        rng=self.rng
        # A brushed crown. Move the origin smoothly along the part and turn
        # the ends into the gather just below the occipital bone.
        for side in (-1,1):
            for layer,count in enumerate((10,11,6)):
                for j in range(count):
                    t=(j+rng.uniform(.077,.892))/count
                    w=sin(t*pi)
                    x=13-19*t
                    y=-114+127*t
                    h=1632+41*sin(.14+2.696*t)
                    v=layer*4.519
                    z=6.62*cos(pi*3*t+side)
                    path=[(x,y,h-7), (side*(34+7*w)+7,y-4+11*t,h+14+v),
                        (side*(63+v),y+9+12*t,h-4+v),(side*(77+v),y+31,1619+35*w+v),
                        (side*(79+v),y+53,1596+32*w+v),(side*(75+v),y+76,1572+26*w+v),
                        (side*(61+v),y*.38+52,1558+21*w+v),(side*(34+v),65+v,1558+z),
                        (side*8,76+v,1550+z),(side*(-14),74+v,1542+z)]
                    if layer==0:self.section(path,17,5.46,0,.277*side,42,2)
                    elif layer==1:self.section(path,11.68,4.17,rng.choice((0,1,1,2)),.211*side,46,4)
                    else:self.section(path,7.5,2.06,rng.choice((3,4)),.39*side,44,6)
        # A crossed pair of woven side sections over the gather.
        for side in (-1,1):
            for i in range(11):
                u=i/10
                path=[(side*54,-9,1617+14*u),(side*74,19,1596+18*u),
                     (side*60,54,1581+15*u),(side*31,84,1566+19*u),(side*10,96,1555+14*u),
                     (side*(-6),98,1549+19*u),(side*(-22),88,1533+24*u)]
                self.section(path,7.27,2.87,3 if i%3==0 else 1,.26,32,2)
        # The half pony sweeps diagonally, easing out into the longer back.
        for k in range(16):
            q=(k-7.5)/7.5
            a=1-q*q
            z=rng.uniform(-12,12)
            path=[(11*q,71,1566),(16*q,88,1552+z*.31),(26*q+4,102+6*a,1520),
                (32*q+9,113+6*a,1475),(39*q+11,129+8*a,1413),
                (49*q+8,146+11*a,1347),(55*q-7,153+12*a,1297),
                (49*q-27,148+7*a,1246),(37*q-38,149+7*a,1206+z),(25*q-30,141,1175+z)]
            self.section(path,10.7,3.82,(1,0,1,2,3)[k%5],.257,48,4,1.28)

    def surround(self):
        rng=self.rng
        # Off-centre bangs turn at the temples instead of cutting across the eyes.
        for side in (-1,1):
            for layer,count in enumerate((6,9,8)):
                for i in range(count):
                    t=(i+.4)/count
                    s=rng.uniform(-1.441,1.614)
                    d=layer*3.384
                    if side<0:
                        ctrl=[(15-6*t,-117+14*t,1623+14*t),(3,-134+9*t-d,1631+21*t+d),
                           (-21,-145+9*t-d,1624+33*t+d),(-45,-133+9*t-d,1610+38*t+d),
                           (-61-7*t,-109+5*t-d,1591+34*t),(-68-9*t-d,-87+8*t,1577+23*t),
                           (-75-7*t-d,-65+9*t,1575+20*t),(-78-d,-24,1571+24*t),
                           (-68,15,1562+26*t),(-55,47,1562+17*t)]
                    else:
                        ctrl=[(16-7*t,-112+19*t,1624+17*t),(34,-125+14*t-d,1630+25*t+d),
                           (54+7*t,-107+13*t-d,1619+27*t+d),(68+5*t+d,-83+13*t,1601+21*t),
                           (76+d,-57+14*t,1582+23*t),(76+d,-28,1574+22*t),
                           (72,9,1563+17*t),(44,55,1561+17*t)]
                    ctrl=[(x+sin(k*.77)*s,y+cos(k*.521)*s,z+sin(k*1.33)*s)for k,(x,y,z)in enumerate(ctrl)]
                    self.section(ctrl,(14,10,6.3)[layer],(5.39,3.861,2.78)[layer],
                        (0,rng.choice((1,1,2)),rng.choice((3,4)))[layer],side*.327,42,4,1.051)
            # Soft face-framing layers with their own lift, length and taper.
            for j in range(11):
                q=(j-5)/5
                h=rng.uniform(-9,16)
                if side<0:
                    ctrl=[(1+5*q,-121,1639+8*q),(-28,-143+q*3,1627+6*q),
                        (-57,-116-q*3,1601+9*q),(-65+q*2,-99,1571+6*q),
                        (-63+q*3,-106,1546),(-69+q*5,-111,1512),
                        (-80+q*6,-97+3*q,1481),(-84+q*5,-88,1441),
                        (-78+q*6,-109,1414+h),(-68+4*q,-126,1389+h)]
                else:
                    ctrl=[(37,-102,1628+7*q),(60,-97-q*4,1598+7*q),
                        (65+q*2,-83,1576+6*q),(63+q*2,-93,1546),
                        (67+4*q,-92,1519),(66+3*q,-82,1496+h),(58+q,-85,1472+h)]
                self.section(ctrl,5.73 if side<0 else 2.728,1.914,
                    (1,3,1,0,3,2,1,3,0,1,4)[j],side*.513,46,5,.849,side)
        # A longer lock falls on one shoulder and runs down the outside of the lapel.
        for j in range(14):
            q=(j-6.5)/6.5
            h=rng.uniform(-19,33)
            ctrl=[(-68,-16,1586+9*q),(-78+6*q,-8,1543),(-81+9*q,-20,1504),
                (-83+11*q,-44,1476),(-99+14*q,-57,1444),(-113+14*q,-74,1415),
                (-114+14*q,-93+q*7,1381),(-103+15*q,-136+q*7,1338),(-107+14*q,-191,1298),
                (-119+13*q,-211+q*3,1262+h*.33),(-126+11*q,-207+4*q,1211+h*.65),
                (-102+18*q,-201+q*3,1174+h)]
            self.section(ctrl,6.41,2.82,(0,1,1,3,2,4)[j%6],.61*q,50,4,.824,-1)

    def build(self):
        self.undercoat()
        self.shoulder()
        self.swept()
        self.surround()
        fringe(self)
        temple(self)
        windblown(self)
        hairline(self)
        contour(self)
        cap(self)
        # Do not lift short flyaways over the full length of the back curtain.
        self.silk=list(self.surface_threads())
        roots(self)
        drape(self)
        f=self.f
        ob=make_object('Camellia half-up',f.stable+'.hollywood-waves',f.export,self.vertices,self.faces,
                  self.uv,self.palette,self.slots)
        ob.data.uv_layers.active.name=f.uv
        bind_skin(ob,f.rig,[weights(v) for v in self.vertices])
        f.strokes('Combed ends',self.silk,self.palette[:3],weights,3)
        print('Sections',len(self.vertices),'outer fibres',len(self.silk),flush=True)

def groom(f):
    Coffee(f).build()

def fringe(h):
    # A soft diagonal fall stops short of the eye. Narrow wisps start
    # within the top part and separate into shorter, staggered ends.
    rng=h.rng
    for j in range(28):
        q=(j+.21)/28
        y=3*sin(j*2.453)
        x=2.14*cos(j*1.461)
        reach=rng.uniform(-7.,9.)
        path=[(14-6*q,-112+12*q,1621+18*q),
            (8-4*q,-139+10*q+y,1630+25*q),
            (-12+2*x,-153+6*q+y,1620+32*q),
            (-32+x,-151+7*q+y,1609+31*q),
            (-49-8*q+x,-132+12*q+y,1597+26*q),
            (-58-9*q,-109+y,1583+25*q),
            (-59-13*q,-99+y,1564+22*q),
            (-64-12*q,-101+11*q+y,1545+16*q),
            (-73-7*q,-92+12*q+y,1521+16*q+reach),
            (-72-5*q,-81+y,1504+22*q+reach)]
        if j<6:slot=3
        elif j>22:slot=4
        else:slot=[1,2,0,1,3][j%5]
        h.section(path,3.671 if j<6 else 7.075,2.231,slot,-.288,46,6,rng.uniform(.72,1.1),-1)
    # Sweep away from the pin. The finer layers break up the centre seam.
    for j in range(17):
        q=(j+.314)/17
        x=1.92*cos(5*j);z=rng.uniform(-4,6)
        path=[(11,-111,1621+9*q),(15,-135+6*q,1626+19*q),
            (30+x,-143+12*q,1622+26*q),(48+x,-127+12*q,1607+27*q),
            (56+x+7*q,-108+5*q,1588+19*q),(63+6*q,-101+6*q,1568+21*q),
            (67+9*q,-97+9*q,1546+23*q),(60+8*q,-96+12*q,1517+z),
            (56+10*q,-81,1501+z)]
        h.section(path,4.239,1.925,3 if j<4 or j>11 else [0,1,2][j%3],.392,42,6,1,1)
    # Short combed root groups cover the junction without a sharp groove.
    for j in range(20):
        q=j/19
        path=[(14,-121+13*q,1617+21*q),(11,-131+10*q,1628+21*q),
            (-1,-144+9*q,1633+28*q),(-26,-146+5*q,1622+31*q),
            (-42,-131,1612+26*q),(-63,-103,1598+17*q)]
        h.section(path,rng.uniform(2.71,5.42),1.635,[3,1,2,4,1][j%5],-.7,30,5,.835,-1)

def temple(h):
    rng=h.rng
    for s in (-1,1):
        for k in range(12):
            q=k/11
            path=[(s*(31+9*q),-98,1645+18*q),(s*(57+6*q),-82,1628+31*q),
                (s*(71+6*q),-57,1601+23*q),(s*(80+5*q),-29,1582+23*q),
                (s*(81+3*q),5,1568+18*q),(s*(72+5*q),32,1558+12*q),
                (s*53,65,1551+11*q),(s*13,88,1551+7*q)]
            h.section(path,7.831,3.726,(0,1,1,2,3,4)[k%6],.228*s,38,5)
        # Interleaved side falls conceal the seam at the back of the ear.
        for k in range(10):
            q=k/9
            path=[(s*52,-32,1591),(s*(72+5*q),-25+27*q,1557),
                (s*(74+7*q),-13+38*q,1517),(s*(75+6*q),14+25*q,1467),
                (s*(78+9*q),38+35*q,1426),(s*(91+12*q),64+20*q,1371),
                (s*(112+11*q),84+15*q,1317),(s*(118+16*q),104+19*q,1266),
                (s*(105+16*q),118+8*q,1200+33*q),(s*89,110,1162+47*q)]
            h.section(path,6.75,3.321,(1,3,1,0,4)[k%5],s*.37,40,3,1.017)

def windblown(h):
    # Three staggered clusters, with a low fringe to one side and subtle
    # separate ends near the eye. Side locks are still clear of the tray.
    rng=h.rng
    for j in range(23):
        t=j/22
        x=rng.uniform(-1,1);z=rng.uniform(-2.5,2.5)
        path=[(8,-114,1622+27*t),(4,-140+t*5,1627+26*t),
            (-7+x,-156,1616+31*t),(-24-4*t,-155+4*t,1601+32*t),
            (-42-6*t,-144,1591+31*t),(-53-9*t,-129,1583+26*t),
            (-61-9*t,-108,1570+16*t),(-65-9*t,-96,1547+13*t+z),
            (-62-7*t,-102,1521+24*t+z),(-55-15*t,-111,1507+22*t+z)]
        width=2.68 if j<4 else 5.11
        h.section(path,width,1.837,(3 if j<5 or j>18 else (0,1,2,1,4)[j%5]),-.41,44,5,.796,-1)
    for j in range(17):
        t=j/16
        path=[(15,-114,1624+9*t),(20,-137+4*t,1630+18*t),
             (35,-143,1617+22*t),(49,-128+6*t,1602+19*t),
             (57+7*t,-112+3*t,1584+23*t),(65+7*t,-93+7*t,1561+26*t),
             (65+8*t,-88+7*t,1548+18*t),(60+14*t,-93+11*t,1529+19*t)]
        h.section(path,3.963,1.413,[3,4,2,1,3,1][j%6],.37,38,5,.823,1)
    # At the nape float a few separated waves over the dense dark curtain.
    for s in (-1,1):
        for j in range(12):
            t=j/11
            path=[(s*44,28,1583),(s*69,37,1561),(s*77,36+t*22,1515),(s*(77+t*12),59+t*13,1470),
                  (s*(97+t*13),89+t*9,1406),(s*(113+t*13),104+t*16,1352),
                  (s*(139+t*4),103+t*23,1272),(s*(126+t*13),114+t*23,1201+17*t),
                  (s*(97+t*17),110+t*25,1160+13*t),(s*(80+t*11),135+t*23,1149+14*t)]
            h.section(path,7.58,2.04,(1,3,2,3,1,4)[j%6],.53*s,37,3,1.037)
    for j in range(14):
        u=j/13
        path=[(16,-105+31*u,1642),(6,-123+19*u,1644+13*u),
            (-22,-117+19*u,1647+23*u),(-54,-85+27*u,1641+18*u),
            (-77,-41+31*u,1603+29*u),(-80,11+17*u,1572+31*u),
            (-54,67,1567+20*u),(-19,88,1558+11*u)]
        h.section(path,11.6,3.25,(1,2,3,1,0)[j%5],-.43,40,4,1.051)

def contour(h):
    def anchor(p):
        x,y,z=p*1000
        if z>1520:
            crown=min(1,max(0,(z-1616)/79))
            z-=crown*(12*exp(-((x-49)/29)**2)+6*exp(-((x+54)/27)**2))
            z-=crown*3.47*exp(-((x+7)/24)**2)
            temple=exp(-((z-1577)/36)**2-((y-31)/36)**2)
            x*=1.-.115*temple
            if y>12 and z>1525:
                y-=.201*(y-12)*exp(-((z-1574)/47)**2)
        # Narrow the lift at the forehead while keeping a moving upper
        # bank over it. The fine pieces then follow the contour of the head.
        if y< -102 and z>1577:
            y+=6.7*exp(-((z-1626)/17)**2-((x-13)/27)**2)
            z-=3.9*exp(-((z-1631)/19)**2-((x-6)/36)**2)
        return Vector((x,y,z))*.001
    h.vertices=[anchor(v)for v in h.vertices]
    h.silk=[([anchor(q)for q in path],rs,slot)for path,rs,slot in h.silk]

def roots(h):
    # Grow from the actual scalp rather than leaving a painted cap edge.
    surface=Surface(h.f.skin)
    rng=Random(139)
    for j in range(284):
        q=rng.random()
        x=13+rng.uniform(-9.,8.)
        z=1624+24*q+rng.uniform(-2.5,2.5)
        try:pt=surface.front(x*.001,z*.001,0)
        except ValueError:continue
        s=1 if x>13 else -1
        control=[tuple(pt*1000),(x+1.7*s,pt.y*1000-4,z+4),
             (x+6*s,-138+15*q,z+9),(x+17*s,-144+13*q,z+8),
             (x+26*s,-145+10*q,z+2)]
        path=curve([(a+rng.uniform(-.8,.8),b+rng.uniform(-2.1,2.1),c+rng.uniform(-1.5,1.5))for a,b,c in control],13)
        r=rng.uniform(.000082,.000164)
        h.silk.append((path,[.000009+r*max(0.,sin(k*pi/13))**.59 for k in range(14)],rng.choice((0,0,1,1,2))))

def hairline(h):
    rng=h.rng
    # A small S-curve through the part. Cover the ridge with overlapping fine
    # hairs that turn with the part instead of exposing square root caps.
    for j in range(21):
        u=j/20
        d=rng.uniform(-2.2,1.7)
        path=[(8+3*u,-121+8*u,1613+11*u),(9,-133+4*u,1623+14*u),
            (-1+3*u,-152+6*u,1623+23*u+d),(-20,-157+3*u,1614+24*u+d),
            (-39-6*u,-147+6*u,1603+21*u),(-55-8*u,-124+4*u,1589+16*u),
            (-62-9*u,-105+7*u,1569+21*u),(-63-11*u,-102+7*u,1549+23*u)]
        h.section(path,4.672,1.54,3 if j<6 or j>15 else [1,2,4][j%3],-.424,44,4,.862,-1)
    for j in range(14):
        u=j/13
        path=[(12,-124,1618+8*u),(16,-135,1628+16*u),
            (28,-146+6*u,1621+19*u),(44,-138+4*u,1610+21*u),
            (56,-117+4*u,1596+19*u),(62+5*u,-106,1579+21*u),
            (60+9*u,-103,1551+20*u),(61+6*u,-98,1534+21*u)]
        h.section(path,4.24,1.94,3 if j<4 else [1,2,3,4][j%4],.371,38,4,.853,1)
    for j in range(15):
        u=j/14
        path=[(8,-118+33*u,1631+27*u),(-7,-120+27*u,1656+21*u),
            (-28,-94+27*u,1675+14*u),(-46,-43+22*u,1673+8*u),
            (-46,-2+13*u,1666-17*u),(-33,41,1642-19*u),
            (-18,68,1603-9*u),(-10,78,1564+4*u)]
        h.section(path,9,2.88,(0,1,2,3,1,3)[j%6],-.277,41,4,1.06)
    # Broken edges on either side of the cheek.
    for s in (-1,1):
        for k in range(6):
            t=k/5
            h.section([(s*41,-112,1614+13*t),(s*59,-108,1594+11*t),
                 (s*61,-104,1573+8*t),(s*65,-111+12*t,1557),
                 (s*62,-102+9*t,1531),(s*56,-98+16*t,1511+18*t)],
                2.11,1.1,3,.41,26,4,.772,s)

def drape(h):
    # Smooth envelope of the collar and bust. The movement to the surface
    # fades over a full shoulder cross-section; the close layers retain
    # separate offsets, without a kink where a strand leaves the collar.
    def rest(p):
        x,y,z=p*1000
        if x>=-63 or y>=-39 or z>1433:return p
        def fall(a,b,v):
            u=min(1,max(0,(v-a)/(b-a)))
            return u*u*(3-2*u)
        weight=fall(63,101,-x)*fall(39,84,-y)*fall(0,77,1433-z)
        # Sample a continuous easing curve, independent of seam geometry.
        envelope=-79-135*fall(0,184,1411-z)+30*fall(0,89,1238-z)
        gap=envelope-y
        shift=.568*max(0,gap-26)-.777*max(0,.34-gap)
        return p+Vector((0,.001*weight*shift,0))
    h.vertices=[rest(v)for v in h.vertices]
    h.silk=[([rest(v)for v in pts],r,slot)for pts,r,slot in h.silk]


def cap(h):
    # A continuous underlayer fitted to the skull lies beneath both banks.
    # Render from the top as well as from the face so the part does not open
    # into a hole regardless of the directions taken by the crossing locks.
    scalp=Surface(h.f.skin).bvh
    rows=[]
    for y in np.linspace(-.108,.034,48):
        row=[]
        for x in np.linspace(-.052,.052,42):
            pt=scalp.ray_cast(Vector((x,y,1.742)),Vector((0,0,-1)),.129)[0]
            if pt is None:pt=Vector((x,y,1.611))
            extra=.00164+.00026*sin(271*x+6.4*y)+.00017*cos(67*x-5.3*y)
            row.append(pt+Vector((0,0,extra)))
        rows.append(row)
    h.surface(rows,0,4.173)
    # Fine directional sections fan out either side of the root. No blunt end
    # terminates at the apex or in the middle of the hairline.
    for s in (-1,1):
        for j in range(9):
            u=j/8
            path=[(11-9*u,-109+51*u,1632+25*u),(8+s*9,-112+55*u,1655+21*u),
                (s*27+4,-91+57*u,1667+14*u),(s*44,-67+67*u,1662-3*u),
                (s*57,-31+62*u,1656-17*u),(s*54,14+43*u,1623-19*u),
                (s*27,66,1584-4*u),(s*11,77,1560)]
            h.section(path,9.12,3.41,(0,1,3,1,0,2)[j%6],.387*s,35,2,1.24)

    for j in range(10):
        u=j/9
        path=[(8,-98+11*u,1639+18*u),(5+3*u,-109+19*u,1652+21*u),
            (-4+13*u,-89+16*u,1671+8*u),(-14+29*u,-48+8*u,1683-4*u),
            (-18+32*u,-7+9*u,1676-3*u),(-12+25*u,41+6*u,1643-5*u),(-7+15*u,62,1610)]
        h.section(path,5.62,2.38,(1,0,2,3,0)[j%5],.223,30,2)
