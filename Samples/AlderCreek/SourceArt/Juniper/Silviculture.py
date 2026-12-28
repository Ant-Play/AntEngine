"""Tree roots, pollarded oaks and grey pines positioned on the walkable Cedar Heights field."""
import bpy,random,math
from math import cos,sin,pi,tau
from mathutils import Vector
from Buildings import extend
from CoachSurface import Shell,samples,arc
from DistrictGeometry import alder_spray,bark_limb
from Orchard import needles
from Habitat import Survey,ALDERS,ROOTS,NEW_TREES
from PrepareArt import write_json
from GroundMosaic import apply

UP=Vector((0,0,1))


def radial(a):return Vector((cos(a),sin(a),0))


def rootplate(p,survey,x,y,w,bark,peel,moss,rng):
    # Actual ground is sampled along each fork, including the lateral toe.
    r=w*.044
    for j in range(9):
        a=2.39996*j
        d=radial(a);v=radial(a+pi*.5)
        span=r*rng.uniform(3.7,6.8)
        points=[]
        for t in samples(0,1,15):
            u,q,_=Vector((x,y,0))+d*(.59*r+t*span)+v*(.123*span*sin(5.4*t+j)*sin(t*pi))
            h=survey.surface(u,q)
            points.append(Vector((u,q,h+.236*(1-t)**6-.036*t+.016*sin(8*t))))
        bark_limb(p,points,[r*(.48-.443*i/15)for i in range(16)],bark,9)
        t=5+j%3
        runner=points[t]
        split=[runner]
        for k in range(1,6):
            u,q,_=runner+d*(.072*k)+v*((-1)**j*.033*k)
            split.append(Vector((u,q,survey.surface(u,q)+.023-.008*k)))
        bark_limb(p,split,[r*(.219-.037*k)for k in range(6)],peel,7)
        if j%3==1:
            for k in (1,2,3):
                p.oval(points[k]+UP*.032,(.041,.031,.024),moss,7,13)


def trunk_scar(p,obj,x,y,z,radius,height,mat,rng):
    # Fit each fissure to the actual bent bark instead of an ideal cylinder.
    from mathutils.bvhtree import BVHTree
    tree=BVHTree.FromPolygons([v.co for v in obj.data.vertices],[q.vertices[:]for q in obj.data.polygons])
    for i in range(43):
        a=2.399963*i
        start=rng.uniform(.051,.57)
        life=rng.uniform(.307,1.361)
        points=[];width=[]
        for t in samples(0,1,18):
            q=start+life*t
            normal=radial(a+.061*sin(4*q+a)+.029*cos(15*t))
            pt,_,_,_=tree.ray_cast(Vector((x+.043*q,y-.026*q,z+q))+normal*.459,-normal,.45)
            if pt is None or points and (points[-1]-pt).length>.134:break
            points.append(pt)
            width.append(.0016+.0061*(1-abs(2*t-1)))
        if len(points)>=6:bark_limb(p,points,width,mat,5)


def oak(trunk,canopy,at,w,h,materials,rng):
    bark,peel,leaf,spray,moss=materials
    crown=Vector(at)
    # Crooked bole and substantial lower scaffold under a broad umbrella.
    spine=[crown+Vector((w*u,w*v,h*q))for u,v,q in (
        (0,0,-.029),(.007,.004,.056),(.016,-.013,.226),(-.022,.003,.364),
        (.007,.031,.512),(-.053,.025,.703),(-.127,.037,.829))]
    bark_limb(trunk,spine,[w*r for r in (.068,.051,.044,.039,.031,.023,.013)],bark,17)
    for i in range(15):
        theta=i*2.39996+rng.uniform(-.11,.11)
        f=i/14
        j=min(5,2+int(4*f))
        base=spine[j].lerp(spine[j+1],.36)
        outer=radial(theta)
        cross=radial(theta+pi/2)
        reach=w*(.524-.298*f)*rng.uniform(.788,1.069)
        mid=base+outer*reach*.46+UP*(h*.049)+cross*rng.uniform(-.19,.19)
        tip=crown+outer*reach+UP*(h*(.656+.296*f))
        knee=mid.lerp(tip,.584)-UP*.197
        bark_limb(trunk,[base,mid,knee,tip],[w*r for r in (.026,.019,.0089,.0041)],bark,10)
        for k in range(7):
            s=rng.uniform(.238,.961)
            root=mid.lerp(knee,s*2) if s<.5 else knee.lerp(tip,s*2-1)
            limb=root+cross*(-1)**k*rng.uniform(.214,.658)+UP*rng.uniform(.211,.569)+outer*.114
            crotch=root.lerp(limb,.547)+outer*.081
            bark_limb(trunk,[root,crotch,limb],[.032,.018,.0046],peel,6)
            for b in range(5):
                d=radial(2.4*b+theta)+UP*rng.uniform(-.53,.77)
                span=rng.uniform(.381,.613)
                alder_spray(canopy,limb,d,span,rng.uniform(.69,.947),rng.uniform(-1.34,1.34),-.157,leaf)
                # Smaller, solid edge leaves below the larger sprays.
                tip2=limb+d.normalized()*(span*.58)
                bark_limb(trunk,[limb,tip2],[.0039,.0017],peel,4)
                side=d.cross(UP).normalized()
                for l in (-1,1):
                    dc=(side*l+outer*.57+UP*rng.uniform(-.43,.41)).normalized()
                    edge=dc.cross(UP).normalized()
                    end=tip2+dc*rng.uniform(.095,.156)
                    ridge=(end+tip2)*.5+UP*.01
                    canopy.panel([tip2,ridge+edge*.026,end,ridge-edge*.026],moss)


def pine(trunk,canopy,at,w,h,materials,rng):
    bark,peel,leaf,spray,moss=materials
    foot=Vector(at)
    path=[foot+Vector((.283*t*t,.072*sin(4*t),t*h))for t in samples(-.029,1,16)]
    bark_limb(trunk,path,[h*(.023*(1-i/17)**1.15+.001)for i in range(17)],bark,15)
    for i in range(4,16):
        f=i/16;root=path[i]
        for j in range(8-i//6):
            theta=2.4*j+1.83*i
            d=radial(theta); perp=radial(theta+pi/2)
            length=w*(.65-.55*f)*rng.uniform(.87,1.14)
            end=root+d*length+UP*(length*(-.38+f*f*.96))
            mid=root.lerp(end,.61)-UP*(length*.121)
            bark_limb(trunk,[root,mid,end],[.033*(1-f)+.012,.022,.0022],peel,6)
            for k in range(8):
                t=rng.uniform(.049,.958)
                twig=root.lerp(mid,t/.61) if t<.61 else mid.lerp(end,(t-.61)/.39)
                arm=(d*.63+perp*.916*(-1)**k+UP*rng.uniform(-.74,.27)).normalized()
                span=(.573-.216*f)*rng.uniform(.821,1.137)
                alder_spray(canopy,twig,arm,span,.847,rng.uniform(-.945,.903),-.076,spray)
                if k%2==0:alder_spray(canopy,twig,arm,span,.824,1.529,-.043,spray)
            if j%2==0 and i<10:
                for l in range(2):trunk.oval(mid+perp*(l*.054)+UP*(-.039),(.024,.024,.052),peel,8,12)
    for j in range(7):
        alder_spray(canopy,path[15],UP+radial(2.4*j)*.374,h*.106,.57,.82*j,.018,spray)


def stands(o,pal,work):
    survey=Survey()
    apply(o['district.homes.terrain'],pal,survey)
    from GardenRooms import dress
    dress(o,pal,survey)
    rng=random.Random(26561)
    bark=pal.materials['Alder ridged gray bark']
    silver=pal.materials['Alder branch silver bark']
    leaf=pal.materials['Alder street branch leaf spray']
    moss=pal.plain('Live oak spring leaf',(.107,.173,.037),.717,double=True)
    spray=needles(pal)
    spray['antDiffuseWrap']=.432
    leaf['antDiffuseWrap']=.358
    materials=(bark,silver,leaf,spray,moss)
    trunk=[Shell('Living root and limbs','work.wood',.241) for _ in ROOTS]
    foliage=[Shell('Shoots and undergrowth','work.shoots',.262)for _ in ROOTS]
    items=[]
    for i,(before,after) in enumerate(zip(ALDERS,ROOTS)):
        x,y,w,h=after
        z=survey.surface(x,y)
        key=f'district.homes.alder.{i:02}'
        stem=o[key+'.trunk']
        crown=o[key+'.leaves']
        # Locate the root ring from the actual author geometry. Its centre
        # was created two percent of the height below the original terrain.
        ring=[v.co.copy() for v in stem.data.vertices[:16]]
        ctr=sum(ring,Vector())/16
        assert math.hypot(ctr.x-before[0],ctr.y-before[1])<.01,(key,ctr,before)
        delta=Vector((x,y,z-.02*h))-ctr
        old=min(v.co.z for v in stem.data.vertices)
        for obj in (stem,crown):
            for v in obj.data.vertices:v.co+=delta
            obj.data.update()
        # Sixteen trunk rings followed by the original seven three-ring roots.
        # Lower each end into soil, including the downhill half of the flare.
        for v in stem.data.vertices[8*16:8*16+7*24]:
            pos=v.co
            if (v.index-128)%24>=16:
                pos.z=survey.surface(pos.x,pos.y)-.008+.59*(pos.z-z)
        stem.data.update()
        rootplate(trunk[i],survey,x,y,w,bark,silver,moss,rng)
        trunk_scar(trunk[i],stem,x,y,z,w*.042,h,silver,rng)
        items.append(dict(at=[x,y,z],kind='alder',oldBase=old,delta=list(delta),owner=key,diameter=w*.088))
        print('ALDER',i,'old',round(old,4),'ground',round(z,4),'change',list(delta),flush=True)

    def nearest(x,y):
        return min(range(len(ROOTS)),key=lambda i:math.hypot(ROOTS[i][0]-x,ROOTS[i][1]-y))
    for x,y,w,h,kind in NEW_TREES:
        z=survey.surface(x,y)
        i=nearest(x,y)
        rootplate(trunk[i],survey,x,y,w,bark,silver,moss,rng)
        maker=oak if kind=='oak' else pine
        maker(trunk[i],foliage[i],(x,y,z),w,h,materials,rng)
        items.append(dict(at=[x,y,z],kind=kind,owner=f'district.homes.alder.{i:02}',
            diameter=w*.099 if kind=='oak'else h*.041))

    from Uplands import populate
    areas=populate(survey,trunk,foliage,pal,nearest)
    for i in range(len(ROOTS)):
        key=f'district.homes.alder.{i:02}'
        wood=o[key+'.trunk']
        if trunk[i].faces:
            extend(wood,trunk[i])
            wood['antVirtualGeometry']=True
        if foliage[i].faces:extend(o[key+'.leaves'],foliage[i])
    write_json(work/'block/trees.json',dict(trees=items,cover=areas))


def build(group,export,o,pal,work):
    if group=='Hillside':stands(o,pal,work)
    elif group=='Canopy':
        from GroveBatches import partition
        partition(o,work)

