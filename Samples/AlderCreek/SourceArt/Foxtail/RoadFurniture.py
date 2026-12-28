"""Flush covers, cold-pour crack repairs, gutters, tie bolts and concrete joints."""
from math import sin,cos,tau,pi,hypot
import random
import bpy
from CoachSurface import Shell,arc,samples
from RoadProfile import road_z
from Buildings import extend


def utility_cover(p,x,y,r,mats,rng):
    iron,shadow,zinc,tarmac,edge=mats
    # The plate is tangent to the crown. Keep the painted and tread routes intact.
    h=road_z(y)+.0027
    slope=(road_z(y+.1)-road_z(y-.1))/.2
    base=len(p.vertices)
    for radius,mat in ((1.081,shadow),(1.049,tarmac),(1.017,iron),(.973,zinc),(.949,shadow),(.912,iron)):
        depth=(1.1-radius)*.021
        p.turned((x,y,h),[(r*radius,-.001),(r*radius,depth),(r*radius-.002,depth+.001)],mat,76)
    for k in range(8):
        a=k*pi*.25
        xx=x+cos(a)*r*.983;yy=y+sin(a)*r*.983
        p.turned((xx,yy,h+.0036),[(.007,0),(.007,.0012)],shadow,8)
    for r0 in (.345,.775):
        p.tube([(x+r0*r*cos(a),y+r0*r*sin(a),h+.0056) for a in arc(70)],.0026,edge,6)
    for k in range(-9,10):
        for j in range(-9,10):
            u=(j+.5*(k%2))*.082
            v=k*.088
            if not .405<hypot(u,v)<.728:continue
            p.box((x+u*r,y+v*r,h+.0065),(.017,.011,.0037),edge if rng.random()<.73 else iron)
    for j in (-1,1):
        p.box((x+j*r*.82,y,h+.0051),(.024,.061,.0017),shadow)
    for k in range(7):
        a=tau*k/7
        p.tube([(x+d*r*cos(a),y+d*r*sin(a),h+.0067) for d in (.09,.295)],.0031,edge,6)
    p.turned((x,y,h+.0059),[(r*.134,0),(r*.113,.004)],zinc,24)
    for i in range(base,len(p.vertices)):
        a,b,c=p.vertices[i]
        p.vertices[i]=a,b,c+(b-y)*slope


def repairs(p,mats,rng):
    iron,shadow,zinc,tarmac,edge=mats
    def crack(x,y,a,n,r,fork=True):
        # Weld the pair of strips around each joint. Side positions are
        # recalculated on the cross slope to avoid buried ends at a grade change.
        nodes=[]
        for j in range(n):
            b=a+rng.uniform(-.392,.392)+.105*sin(j*1.51)
            d=rng.uniform(.04,.127)
            w=r*rng.uniform(.55,1.25)*min(1,(j+.11)/4,(n-j)/4)
            if not -9.71<y<-3.115 or not -24.77<x<34.72 or min(abs(x-8.5),abs(x+5.6))<1.48:break
            nodes.append((x,y,b,w))
            if fork and rng.random()<.074 and j>4:
                crack(x,y,b+rng.choice((-1,1))*1.17,rng.randint(4,18),r*.56,False)
            x+=cos(b)*d;y+=sin(b)*d;a=a*.64+b*.36
        if len(nodes)<3:return
        def point(i,t):
            xx,yy,b,w=nodes[i]
            u=xx+t*w*sin(b);v=yy-t*w*cos(b)
            return u,v,road_z(v)+.00245+.00051*cos(t*3.14)
        p.sheet(range(len(nodes)),[-1,-.81,-.317,.18,.65,.839,1],point,(0,0,1),tarmac,(1.6,.044))
    for x,y,a,n,w in [(-2.05,-8.7,1.453,39,.021),(2.72,-6.335,.32,32,.016),
                       (13.48,-8.808,1.859,58,.028),(-16.7,-6.4,.32,47,.023),(-8.62,-4.73,1.74,27,.017),
                       (2.638,-4.77,1.936,29,.016),(-.883,-5.22,-.464,23,.009),(22.81,-8.41,1.837,51,.016)]:
        crack(x,y,a,n,w)


def street(o,pal,maps):
    M=bpy.data.materials
    rng=random.Random(11484)
    dirt=pal.plain('Oxidized iron fastener',(.096,.068,.037),.639,.714)
    silver=M['Street lamp rim bronze']
    steel=M['Storm drain cast iron']
    dark=M['Storm drain recess']
    tar=pal.plain('Poured bitumen',(.013,.012,.011),.486,.06)
    p=Shell('Drainage and macadam repairs','repairs',.51)
    mats=(steel,dark,silver,tar,dirt)
    for x,y,r in ((-2.583,-5.854,.311),(5.15,-7.216,.297),(-11.85,-8.106,.316),(16.226,-5.776,.328),(30.71,-7.14,.303)):
        utility_cover(p,x,y,r,mats,rng)
    repairs(p,mats,rng)
    for x in (-16.4,-2.8,10.6,23.8):
        for y in (-3.186,-9.687):
            z=road_z(y)
            for s in (-1,1):
                p.box((x+s*.334,y,z+.003),(.023,.246,.007),steel)
                for sign in (-1,1):
                    p.turned((x+s*.337,y+.087*sign,z+.0057),[(.009,0),(.009,.004)],dirt,7)
            if y<-8:
                p.box((x,y,z+.001),(.662,.224,.004),dark)
                for j in range(23):
                    p.box((x-.314+j*.0285,y,z+.0038),(.012,.221,.004),steel)
    extend(o['district.street.traffic_paint'],p)
    # Iron lamp feet, service hatch, ground anchors and the joint at the cap.
    for i in range(5):
        obj=o['district.street.lamp.'+str(i).zfill(2)]
        x=(-18.4,-7.9,7.48,19.9,29.4)[i]
        y=-2.30
        metal=M['Street lamp painted iron']
        p=Shell('Streetlight joint castings','bases',.5)
        p.turned((x,y,.022),[(.342,0),(.342,.012),(.336,.038),(.321,.049),(.278,.055)],metal,44)
        for j in range(4):
            a=pi*.5*j+.651
            u=x+.306*cos(a);v=y+.306*sin(a)
            p.turned((u,v,.072),[(.024,0),(.023,.005)],dirt,14)
            p.turned((u,v,.077),[(.016,0),(.015,.018),(.012,.023)],steel,6)
        p.box((x,y-.097,.878),(.095,.019,.236),metal)
        for dz in (.79,.968):p.roll((x,y-.101,dz),(0,-1,0),[(0,.008),(.011,.008)],silver,8,True)
        extend(obj,p)

def build(group,export,obj,pal,maps):
    if group=='PublicRealm':street(obj,pal,maps)
