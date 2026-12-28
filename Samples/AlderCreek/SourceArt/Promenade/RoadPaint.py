"""Worn, single-surface stripes following the surveyed road deck."""
from math import ceil, sin
from RoadProfile import road_z


def stripe(p,rng,mat,x0,x1,y0,y1,*,vertical=False,wear=.15):
    # Subdivide the stripe along its long axis. Small chips expose actual road material.
    length,breadth=(y1-y0,x1-x0) if vertical else (x1-x0,y1-y0)
    n=ceil(length/.031)
    edge=min(breadth*.14,.018)
    def row(j):
        d=j*length/n
        fade=.33+.35*(1+sin(d*11+2*x0+y0))
        left=edge*(rng.random()**2.6+.043)*fade
        right=breadth-edge*(rng.random()**2.6+.043)*fade
        center=breadth*(.51+.079*sin(3*d+17*x0))
        points=[]
        for u in (left,center*.48,center,center*.5+breadth*.5,right):
            x,y=(x0+u,y0+d) if vertical else (x0+d,y0+u)
            points.append((x,y,road_z(y)+.00223))
        return points
    a=row(0)
    for i in range(n):
        b=row(i+1)
        for j in range(4):
            if rng.random()<wear*(.89 if j in (0,3) else .17):continue
            corners=[a[j],b[j],b[j+1],a[j+1]][::-1 if vertical else 1]
            if rng.random()<wear*.21:corners.pop(rng.randrange(4))
            p.panel(corners,mat,[(x/.83,y/.83) for x,y,z in corners])
        a=b
