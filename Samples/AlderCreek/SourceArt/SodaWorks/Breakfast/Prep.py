"""Citrus station. The knife and fruit are local to the existing scanned cutting board."""
from math import cos, sin, exp, pi, tau
from random import Random
from CoachSurface import arc,samples


def half_lime(p,f,at,angle,tilt):
    rng=Random(939)
    start=len(p.vertices)
    rind=f.plain('Lime peel',(.239,.311,.027),.34)
    pith=f.plain('Albedo pith',(.778,.755,.378),.616)
    fruit=[f.plain('Lime pulp '+str(i),rgb,.312) for i,rgb in enumerate(
        ((.466,.556,.119),(.535,.624,.163),(.614,.678,.252),(.655,.695,.352)))]
    p.turned((0,0,0),[(.009,0),(.016,.003),(.023,.009),(.028,.016),(.03,.021),
                       (.031,.031),(.0304,.033)],rind,52)
    p.turned((0,0,0),[(.029,.0329),(.0286,.0334)],pith,56)
    for i in range(10):
        a=tau*i/10
        low=a+.017
        high=a+tau/10-.013
        def flesh(u,s):
            r=.003+.023*s+.00038*sin(a*8+s*.8)
            return (r*cos(u),r*sin(u),.0335+.00072*sin(pi*s)+.00019*sin(u*24+s))
        p.sheet(samples(low,high,8),samples(0,1,7),flesh,(0,0,1),fruit[i%2])
        for j in range(11):
            u=rng.uniform(low+.014,high-.013)
            t=rng.uniform(.19,.86)
            p.sweep([flesh(u+sin(q*pi)*.011,t+.13*q) for q in (0,.5,1)],rng.uniform(.00021,.00049),
                    rng.choice(fruit),4)
    p.turned((0,0,.0334),[(.003,0),(.003,.0015)],pith,16)
    p.vertices[start:]=[(x,y*cos(tilt)-z*sin(tilt),y*sin(tilt)+z*cos(tilt))for x,y,z in p.vertices[start:]]
    z=min(v[2] for v in p.vertices[start:])
    p.pose(start,at[0],at[1],at[2]-z,angle)


def knife(p,f):
    # A ground bevel on the blade, separate tang and riveted rosewood scales.
    first=len(p.vertices)
    wood=f.milled('Rosewood scales',(.257,.136,.083),.352,0,917)
    p.press([(0,0,0,.055,.011,.009),(.002,0,0,.055,.012,.009),
             (.008,0,0,.053,.012,.009)],wood,6)
    p.press([(.008,0,0,.055,.0115,.009),(.01,0,0,.055,.0115,.009)],f.steel,6)
    p.press([(.01,0,0,.052,.012,.008),(.015,0,0,.053,.012,.009),
             (.018,0,0,.05,.009,.008)],wood,6)
    for x in (-.033,0,.033):
        p.turned((x,0,.0178),[(.0034,0),(.0034,.0007),(.003,.0009)],f.brass,14)
    p.box((.052,0,.009),(.009,.025,.017),f.chrome)
    def edge(u,v):
        y=.011-v*(.031*(1-u**2.48)+.002)
        return (.054+.117*u,y-.006*u**5,.0091-.003*u+.00066*(1-v))
    p.sheet(samples(0,1,19),(0,.92),edge,(0,0,1),f.steel)
    p.sheet(samples(0,1,19),(.92,1),edge,(0,0,1),f.chrome)
    p.sweep([edge(u,0)for u in samples(0,1,19)],.00104,f.chrome,6)
    p.pose(first,3.379,4.755,1.1566,-.194)


def station(p,f):
    # The centre of this board has a slightly raised cutting surface.
    half_lime(p,f,(3.326,4.864,1.1563),-.916,.46)
    half_lime(p,f,(3.558,4.807,1.1563),-.15,-.092)
    knife(p,f)
    rng=Random(22)
    drops=f.plain('Lime drops',(.405,.317,.129),.124)
    for j in range(18):
        r=rng.uniform(.00064,.0023)
        p.oval((3.32+rng.uniform(-.028,.043),4.821+rng.uniform(-.024,.007),1.1569),
               (r,r*.8,r*.29),drops,4,8)
