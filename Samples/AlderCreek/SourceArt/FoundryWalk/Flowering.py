"""Peltate leaves, asymmetrical petals, folded veins and seed heads for the street planters."""
from math import cos,sin,tau,pi
from mathutils import Vector
import bpy


def plant(p,root,shade,rand):
    m=bpy.data.materials
    dark=m['Planter waxed leaves']
    green=m['Planter young leaves']
    pollen=m['Planter flower centers']
    flower=m['Planter nasturtium '+shade]
    phase=rand.uniform(0,tau)
    height=rand.uniform(.162,.36)
    reach=rand.uniform(.031,.092)
    def stem(t):
        return Vector((root[0]+cos(phase)*t*reach,root[1]+sin(phase)*reach*t,root[2]+height*t-.021*sin(t*pi)))
    p.sweep([stem(j/6) for j in range(7)],.00325,dark,6)
    for i in range(5):
        az=phase+i*2.4
        a=stem(.23+.131*i)
        size=rand.uniform(.047,.077)*(1.07-.06*i)
        b=a+Vector((cos(az)*size*1.21,sin(az)*size*1.21,rand.uniform(.033,.081)))
        if b.z < .529:b.z=.529
        p.sweep([a,(b+a)*.5-Vector((0,0,.008)),b],.00191,green,5)
        slope=rand.uniform(-.541,.539)
        bend=rand.uniform(.079,.224)
        def at(t,u):
            # The leaf stalk ends near the centre, with shallow corrugations
            # aligned to the radiating veins.
            v=t*tau
            r=size*u*(.926+.065*cos(8*v)+.019*cos(16*v)+.134*cos(v))
            angle=v+az
            z=size*(slope*u*cos(v)+.299*u-bend*u*u*1.85+.042*u*sin(8*v))
            return b+Vector((r*cos(angle),r*sin(angle),z))
        mat=dark if i<3 or rand.random()<.37 else green
        ring=24
        base=len(p.vertices)
        p.vertices.append(tuple(b))
        for r in (.381,.729,1):
            p.vertices.extend(tuple(at(j/ring,r)) for j in range(ring))
        def index(n,j):return base+1+n*ring+(j%ring)
        for j in range(ring):
            p.face([base,index(0,j),index(0,j+1)],mat,True)
            for n in range(2):
                p.face([index(n,j),index(n+1,j),index(n+1,j+1),index(n,j+1)],mat,True)
        if i==3:
            for j in range(8):
                off=Vector((0,0,.00034))
                p.panel([at(j/8-.007,.052)+off,at(j/8,.727)+off,at(j/8+.007,.052)+off],green)
    tip=stem(1.)
    a=rand.uniform(-.93,.88)
    normal=Vector((cos(phase)*a,sin(phase)*a,.886)).normalized()
    x=normal.cross(Vector((0,1,0))).normalized()
    y=normal.cross(x)
    r=rand.uniform(.033,.055)
    if rand.random()<.141:
        p.turned(tip,[(.004,-.012),(.015,.005),(.016,.027),(.009,.037),(.002,.042)],flower,11)
        return
    p.roll(tip,normal,[(-.008,.003),(.008,.014),(.017,.011),(.02,.004)],pollen,13,True)
    for i in range(5):
        angle=i*tau/5+phase
        length=(1.1 if i<2 else .945)*rand.uniform(.93,1.09)
        def petal(u,v):
            radius=r*length*(.07+v*(1-.131*u*u))
            theta=angle+u*(.333+.421*sin(pi*v*.729))
            return tip+radius*(x*cos(theta)+y*sin(theta))+normal*r*(.294*v+.133*u*u+.103*sin(pi*v)+.053*cos(5*u+phase)*v)
        p.sheet([-.99,-.55,0,.55,.99],[0,.32,.68,.91,1.],petal,normal,flower)
        c=tip+(x*cos(angle)+y*sin(angle))*.008
        p.roll(c,normal,[(.012,.0012),(.021,.0014),(.022,.0026),(.025,.0016)],pollen,5,True)


def fill(p,x,y,width,rng):
    for row in range(3):
        count=round(width/.116)
        for j in range(count):
            a=x+(j+.5-count*.5)*.107+rng.uniform(-.027,.027)
            b=y+(row-1)*.141+rng.uniform(-.042,.042)
            color=('orange','cream','apricot','pink')[(j//3+row//2+count)%4]
            plant(p,(a,b,.462),color,rng)
