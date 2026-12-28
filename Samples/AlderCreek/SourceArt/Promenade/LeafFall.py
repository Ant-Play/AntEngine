"""Serrated alder leaves with a raised midrib and a curling margin along the gutters."""
from math import cos, sin, tau, pi
from random import Random

import bpy
from RoadProfile import road_z


def build(k):
    rng=Random(8279)
    m=bpy.data.materials
    leaves=[m['Study dry leaf '+str(j)] for j in range(4)]
    vein=k.paint('midrib',(.203,.123,.031),.81)
    p=k.panel('Windrows at the gutter')
    for x,y in ((-13.8,-3.107),(-8.93,-3.107),(10.78,-3.107),(20.45,-9.799),(-11.46,-9.799)):
        for j in range(94):
            px=x+rng.gauss(0,.994)
            py=y+min(.82,rng.expovariate(8.1))*(-1 if y>-5 else 1)
            if min(abs(px-8.5),abs(px+5.6))<1.59:continue
            if abs(py+3.19)<.22 and min(abs(px-z) for z in (-16.4,-2.8,11.3,23.5))<.421:continue
            if abs(py+9.687)<.16 and min(abs(px-z) for z in (-16.4,-2.8,10.6,23.8))<.389:continue
            t=rng.uniform(0,tau)
            r=rng.uniform(.018,.047)
            width=rng.uniform(.475,.698)
            bend=rng.uniform(-.167,.24)
            curl=rng.uniform(.068,.271)
            pitch=rng.uniform(.022,.116)
            hue=rng.choice(leaves)
            def at(u,v,ridge=0):
                a=(2*u-1)*r
                b=(v+bend*sin(u*pi))*r
                xx=px+a*cos(t)-b*sin(t)
                yy=py+b*cos(t)+a*sin(t)
                # The midrib rests on the road. A bent edge catches light at grazing angles.
                h=(abs(v)*curl+(u-.4)**2*pitch+ridge)*r
                return xx,yy,road_z(yy)+.0026+h
            n=14
            for side in (1,-1):
                def point(i):
                    u=i/n
                    v=.017+width*sin(pi*u**.83)**.813*(.883 if i%2 else 1)
                    return at(u,v*side)
                last=point(0)
                for i in range(n):
                    end=point(i+1)
                    p.panel([at(i/n,0),at((i+1)/n,0),end,last][::side],hue)
                    last=end
            # A tapered petiole follows the spine rather than leaving a detached matchstick.
            seq=(-.167,0,.26,.51,.714,.93)
            for a,b in zip(seq,seq[1:]):
                u,v=.021*(1.1-a),.021*(1.1-b)
                p.panel([at(a,-u,.009),at(b,-v,.009),at(b,v,.009),at(a,u,.009)],vein)
    k.finish('silver.trees.seeds',p,replace=True)
