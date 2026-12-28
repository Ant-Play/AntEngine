"""North row fittings. The menu boards and door events retain their export identities."""
from math import cos, sin, pi
import bpy


def menus(k):
    p=k.panel('Painted easels')
    for i,(x,y,suffix) in enumerate(((-1.858,-.456,'0'),(15.410,-.525,'15'))):
        head=k.objects['street.menu.heading.'+suffix]
        head.location.y=y-.055
        head.location.z=1.056
        head.scale*=.339
        p.box((x,y-.015,.648),(.511,.012,.731),k.dark)
        k.sign(p,(i*1024,0,1024,1360),x,y-.022,.648,.504,.724)
        k.trim(p,x,y-.024,.648,.51,.731,.009,k.brass,.0035)
        p.box((x,y-.029,1.056),(.256,.038,.061),k.green)
        k.trim(p,x,y-.048,1.056,.25,.056,.011,k.brass,.0024)
        for s in (-1,1):
            k.button(p,x+s*.112,y-.048,1.056,.0067)
            k.button(p,x+s*.287,y-.008,1.054,.011)
            p.roll((x+s*.325,y+.034,1.081),(s,0,0),[(-.066,.014),(.0001,.021),(.008,.021),(.012,.013)],k.brass,16,True)
        k.sill(p,x,y-.047,.261,.535,.073,.02,k.wood)
        for j,color in enumerate((k.paper,k.ivory)):
            p.roll((x-.156+j*.092,y-.067,.28),(1,0,0),[(0,.006),(.047+.017*j,.007)],color,14,True)
    k.finish('street.menu',p)


def storefront(k,shop,xc,span,lights,badge):
    p=k.panel('Showcase hardware')
    enamel=bpy.data.materials[shop+' painted millwork']
    brass=bpy.data.materials['Aged copper coping']
    for s,lx in zip((-1,1),lights):
        # Fluted shade hung from a swan-neck bracket under the canvas, clear of the door swing.
        x=xc+s*span/3
        p.roll((lx,-.024,2.493),(0,-1,0),[(0,.092),(.078,.089),(.101,.078),(.11,.048)],enamel,32,True)
        arm=[(lx,-.111,2.493),(lx,-.354,2.493)]
        arm.extend((lx,-.354-.146*sin(j*pi/24),2.347+.146*cos(j*pi/24)) for j in range(1,13))
        p.sweep(arm,.014,k.brass,12)
        p.turned((lx,-.5,2.19),[(.176,.016),(.177,.031),(.143,.049),(.112,.084),(.094,.115),(.05,.131),(.047,.166)],enamel,48)
        for z,r in ((.013,.177),(.028,.174),(.117,.084),(.151,.049)):
            p.turned((lx,-.5,2.19+z),[(r,0),(r+.003,.003),(r+.003,.009),(r,.012)],k.brass,48)
        p.turned((lx,-.5,2.19),[(.041,-.042),(.086,-.024),(.105,.006),(.151,.018)],k.lit,40)
        # Flashed, beaded transom and lower weatherboards keep the broad panels off the sidewalk.
        w=span/3-.263
        for z,y,d,h,mat in ((.082,-.084,.109,.086,enamel),(.128,-.122,.052,.018,brass),
                            (.434,-.113,.043,.022,enamel),(2.402,-.094,.065,.025,brass)):
            k.sill(p,x,y,z,w,d,h,mat)
        count=3 if shop=='bakery' else 4
        for j in range(count):
            px=x+w*((j+.5)/count-.5)
            k.trim(p,px,-.103,.278,w/count-.038,.221,.029,enamel,.011)
            k.trim(p,px,-.111,.278,w/count-.074,.185,.023,brass,.0033)
        for sign in (-1,1):
            for high in (.113,2.414):
                k.button(p,x+sign*(w/2-.033),-.151,high,.009)
        if s==(-1 if shop=='bakery' else 1):
            # Hang signs near the outer reveal, opposite the existing hours signs.
            cx=x+s*.307
            p.box((cx,.058,1.79),(.577,.037,.39),k.dark)
            k.sign(p,(1024*badge,1360,1024,688),cx,.037,1.79,.556,.377)
            k.trim(p,cx,.034,1.79,.572,.386,.017,k.brass,.0055)
            for t in (-1,1):
                a=cx+t*.18
                p.sweep([(a,.054,1.94),(a,.054,2.381),(a,.033,2.404),(a,-.086,2.412)],.004,k.brass,8)
                k.button(p,cx+t*.265,.036,1.963,.006)
    k.finish('street.'+shop+'.joinery',p)


def rear(k):
    # Suspended service porch. No posts or new collision across the service door or the lane.
    p=k.panel('Receiving canopy')
    metal=bpy.data.materials['Cypress ironwork']
    roof=bpy.data.materials['Aged copper coping']
    left,right=14.651,18.01
    x=(left+right)*.5
    for a in (left+.089,right-.089):
        p.box((a,7.965,2.527),(.071,.15,.79),metal)
        p.box((a,8.775,2.743),(.082,1.77,.078),metal)
        p.sweep([(a,7.985,2.201),(a,8.491,2.241),(a,8.763,2.31),(a,8.96,2.491),(a,9.039,2.718)],.019,k.dark,12)
        for h in (2.269,2.56,2.762):k.button(p,a,8.041,h,.017,1)
        p.sweep([(a,7.931,3.273),(a,9.552,2.799)],.012,k.dark,10)
    for j in range(18):
        y=7.932+.098*j
        z=2.852-.004*j
        p.box((x,y,z),(right-left,.0984,.036),roof)
        p.box((x,y+.047,z+.019),(right-left,.008,.012),metal)
    k.sill(p,x,9.648,2.75,right-left+.033,.107,.155,metal)
    for j in range(11):
        a=left+.148+j*.306
        p.turned((a,9.613,2.674),[(.028,-.043),(.039,-.039),(.043,-.028),(.047,-.009),(.047,.011)],k.lit,18)
    k.finish('street.delivery',p)


def parking(k):
    from Buildings import prune
    from random import Random
    from RoadProfile import road_z
    from Promenade.RoadPaint import stripe
    from mathutils import Vector
    obj=k.objects['street.pavement.detail']
    mat=bpy.data.materials['Oatmeal canvas']
    # Remove only the old floating white parking bars, retaining covers and news boxes.
    def marking(name,a,b):
        return name==mat.name and (obj.matrix_world@b).z<-.05
    if prune(obj,marking)!=40*8:raise ValueError('Unexpected parking layout')
    # The tops of the old manholes sat 26 mm above the road and the shells were dead level.
    for v in obj.data.vertices:
        x,y,z=obj.matrix_world@v.co
        if z>=-.05:continue
        for cx,cy in ((-1.96,-6.023),(11.04,-5.81),(22.43,-6.31),(-14.6,-6.092)):
            if abs(x-cx)<.391 and abs(y-cy)<.391:
                h=z+.111+(cy+6.5)*.012
                v.co=obj.matrix_world.inverted()@Vector((x,y,road_z(y)+.39*h-.0027))
                break
    p=k.panel('Inlaid parking bays')
    rng=Random(380)
    for x in (-23.74,-17.42,-9.06,-2.48,3.4,11.16,16.86,22.67,25.8,31.5):
        for s,y in ((-1,-8.74),(1,-4.15)):
            cy=y-.339*s
            stripe(p,rng,mat,x-.191,x+.191,cy-.031,cy+.031,wear=.134)
            a,b=sorted((cy+.031*s,y+.385*s))
            stripe(p,rng,mat,x-.029,x+.029,a,b,vertical=True,wear=.118)
    k.finish('street.pavement.detail',p)


def build(k):
    parking(k)
    k.printed('north')
    menus(k)
    storefront(k,'bakery',-.44,6.32,(-2.26,1.44),0)
    storefront(k,'market',5.63,5.78,(3.96,7.31),1)
    rear(k)
