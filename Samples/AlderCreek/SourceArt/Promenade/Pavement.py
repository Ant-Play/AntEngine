"""Drainage castings, split tree pits and paint following the road surface."""
from math import sin, cos, tau, pi
from random import Random
import bpy
from Buildings import prune
from RoadProfile import road_z
from Promenade.RoadPaint import stripe


def grates(k,m):
    p=k.panel('Split tree grates')
    iron=m['Storm drain cast iron']
    bed=m['Storm drain recess']
    soil=m['Public terrace native ground']
    bronze=m['Street lamp rim bronze']
    metal=m['Service railing sage iron']
    rng=Random(245)
    for x,y,z in ((-13.8,-1.62,.023),(-8.93,-2.28,.025),(10.78,-2.03,.025),
                  (20.45,-11.18,.023),(-11.46,-11.08,.023)):
        # A square outer flange surrounds two half castings. Slots run right through to the bed.
        k.sill(p,x,y,z+.0003,1.086,1.086,.008,bed)
        p.turned((x,y,z+.004),[(.301,0),(.297,.002),(.263,.0045)],soil,48)
        for sign in (-1,1):
            k.sill(p,x,y+sign*.515,z+.009,1.074,.043,.02,iron)
            k.sill(p,x+sign*.515,y,z+.009,.043,.988,.02,iron)
            for r in (.31,.355,.437,.492):
                path=[(x+sign*r*cos(t*pi/52),y+sign*r*sin(t*pi/52),z+.014) for t in range(-26,27)]
                p.sweep(path,.008 if r<.49 else .012,iron,8)
            for j in range(24):
                a=(j-11.5)*pi/24
                dx,dy=sign*cos(a),sign*sin(a)
                start=len(p.vertices)
                length=.496/max(abs(dx),abs(dy))-.306
                p.box((.306+length*.5,0,z+.013),(length,.013,.016),iron)
                p.pose(start,x,y,0,a if sign>0 else a+pi)
            for side in (-1,1):
                a=x+sign*.451
                b=y+side*.451
                p.turned((a,b,z+.015),[(.026,0),(.026,.005),(.024,.009)],metal,24)
                p.turned((a,b,z+.023),[(.012,0),(.012,.004),(.009,.006)],bronze,6)
                p.box((a,b,z+.029),(.012,.002,.001),bed)
                # Corner webs tie the circular lattice back into the frame.
                v=[(x+sign*u,y+side*w,z+.017) for u,w in ((.286,.495),(.495,.286),(.495,.495))]
                p.panel(v[::sign*side],iron)
        for j in range(75):
            a=rng.random()*tau
            r=rng.uniform(.18,.31)
            start=len(p.vertices)
            p.box((0,0,z+rng.uniform(.008,.013)),(rng.uniform(.009,.035),.011,.006),rng.choice((bed,soil,m['Oxidized iron fastener'])))
            p.pose(start,x+r*cos(a),y+r*sin(a),0,a+rng.random())
    k.finish('district.street.tree_grate',p,replace=True)


def drain(k,i,cx,m):
    p=k.panel('Gutter chamber')
    iron=m['Storm drain cast iron']
    tar=m['Poured bitumen']
    bed=m['Storm drain recess']
    bronze=m['Oxidized iron fastener']
    y=-3.201
    k.sill(p,cx,y,-.002,.795,.388,.012,tar)
    k.sill(p,cx,y,.004,.742,.338,.004,bed)
    for s in (-1,1):
        k.sill(p,cx+s*.349,y,.007,.053,.346,.009,iron)
        k.sill(p,cx,y+s*.161,.007,.651,.021,.009,iron)
        k.sill(p,cx,y+s*.142,.009,.646,.009,.007,bronze)
        for t in (-1,1):
            a=cx+s*.349
            b=y+t*.112
            p.turned((a,b,.011),[(.017,0),(.016,.002)],bed,18)
            p.turned((a,b,.012),[(.011,0),(.011,.003),(.008,.004)],bronze,6)
    for j in range(19):
        a=cx+(j-9)*.035
        k.sill(p,a,y,.008,.015,.297,.009,iron)
    k.sill(p,cx,y,.009,.643,.021,.009,iron)
    # All levels, including the underside and the bolts, lie on the same cross slope.
    p.vertices=[(x,y,z+road_z(y)) for x,y,z in p.vertices]
    k.finish(f'district.street.stormdrain.{i:02}',p,replace=True)


def markings(k,m):
    obj=k.objects['district.street.traffic_paint']
    p=k.panel('Crosswalk comb and lane divider')
    rng=Random(952)
    bars=[]
    for face in obj.data.polygons:
        mat=obj.data.materials[face.material_index]
        if not mat.name.startswith('Traffic marking ') or face.normal.z<.9:continue
        points=[obj.matrix_world@obj.data.vertices[v].co for v in face.vertices]
        xs,ys,_=zip(*points)
        bars.append((mat,min(xs),max(xs),min(ys),max(ys)))
    if len(bars)!=41:raise ValueError(f'Expected 28 crossing bars and 13 lane stripes, found {len(bars)}')
    def old(name,a,b):
        # Keep the inlet in the opposite gutter, remove the detached pairs of northern clips.
        if name.startswith('Traffic marking '):return True
        c=obj.matrix_world@((a+b)*.5)
        return name in ('Storm drain cast iron','Oxidized iron fastener') and abs(c.y+3.186)<.126 and (
            min(abs(abs(c.x-x)-.335) for x in (-16.4,-2.8,10.6,23.8))<.011)
    prune(obj,old)
    for mat,x0,x1,y0,y1 in bars:
        stripe(p,rng,mat,x0,x1,y0,y1,wear=.126 if y1-y0>.2 else .073)
    k.finish('district.street.traffic_paint',p)


def build(k):
    m=bpy.data.materials
    markings(k,m)
    grates(k,m)
    for i,cx in enumerate((-16.4,-2.8,11.30,23.5)):
        drain(k,i,cx,m)
