"""Cornices, period window hardware and the grocer's crates."""
import bpy
from math import sin,cos,pi,tau
from random import Random


def fascia(k,shop,x,w):
    p=k.panel('Casework',.72)
    m=bpy.data.materials
    frame=m[shop+' painted millwork']
    stone=m['Indiana limestone']
    flashing=m['Aged copper coping']
    key='street.'+shop
    k.trim(p,x,-.107,3.466,w-.078,.513,.066,flashing,.009)
    k.trim(p,x,-.101,3.466,w-.152,.458,.048,k.brass,.0035)
    for s in (-1,1):
        a=x+s*(w*.5-.23)
        for t in (-1,1):
            k.button(p,x+s*(w/2-.104),-.115,3.466+t*.191,.009)
        p.roll((a,-.103,3.467),(0,-1,0),[(0,.126),(.017,.129),(.029,.12),(.033,.108)],flashing,26,True)
        p.roll((a,-.135,3.467),(0,-1,0),[(0,.101),(.005,.091)],frame,28,True)
        for j in range(7):
            b=j*tau/7
            p.sweep([(a,-.157,3.467),(a+.047*cos(b),-.165,3.467+.047*sin(b)),
                     (a+.084*cos(b),-.139,3.467+.084*sin(b))],.011,k.brass,9)
        # Recessed corbel on each side of the sign.
        a=x+s*(w/2+.074)
        for z,d,h,wid,mat in ((3.096,.106,.081,.127,flashing),(3.205,.204,.153,.154,frame),
                                (3.527,.269,.497,.187,frame),(3.786,.287,.068,.22,stone),
                                (3.84,.346,.05,.251,flashing)):
            k.sill(p,a,-.069,z,wid,d,h,mat)
        for t in (-1,1):
            p.box((a+t*.048,-.206,3.535),(.021,.014,.382),flashing)
        p.roll((a,-.204,3.518),(0,-1,0),[(0,.048),(.016,.056),(.031,.029)],k.brass,18,True)
    for z,d,h,mat in ((3.792,.266,.056,frame),(3.847,.289,.028,flashing),(3.872,.347,.038,stone)):
        k.sill(p,x,-.095,z,w+.224,d,h,mat)
    count=round(w/.209)
    for n in range(count):
        a=x+((n+.5)/count-.5)*(w-.191)
        p.box((a,-.151,3.739),(.094,.129,.085),frame)
        p.box((a,-.213,3.734),(.073,.027,.048),flashing)
    # The sash rail follows each upstairs opening as built, even in the narrow end bays.
    obj=k.objects[key+'.glazing']
    for f in obj.data.polygons:
        pts=[obj.matrix_world@obj.data.vertices[i].co for i in f.vertices]
        lo=min(v.z for v in pts)
        if lo<3:continue
        left=min(v.x for v in pts)
        right=max(v.x for v in pts)
        a=(left+right)/2
        span=right-left
        for z,r,m0 in ((lo+.127,.016,flashing),(lo+.364,.022,frame)):
            p.sweep([(left-.074,-.126,z),(left+.004,-.334,z),(right-.004,-.334,z),(right+.074,-.126,z)],r,m0,12)
        for j in range(10):
            b=a+(j-4.5)*(span-.092)/9
            p.turned((b,-.334,lo+.115),[(.007,0),(.007,.064),(.016,.086),(.016,.123),(.009,.151),(.009,.248)],frame,9)
        for end in (left,right):p.turned((end,-.334,lo+.097),[(.021,0),(.021,.28),(.032,.287),(.019,.319)],k.brass,14)
    k.finish(key+'.store',p)


def crates(k):
    p=k.panel('Fruit stall joinery')
    oak=bpy.data.materials['Salvaged fir']
    for j,x in enumerate((3.418,4.202,6.886,7.654)):
        for s in (-1,1):
            a=x+s*.309
            for h in (.138,.371,.59,.773):
                p.box((a,-.673,h),(.067,.013,.104),k.dark)
                for z in (h-.031,h+.031):k.button(p,a,-.681,z,.007)
            k.sill(p,x+s*.325,-.343,.89,.045,.636,.036,oak)
        # Open lip and hand hole on the lower stack.
        for h in (.231,.465,.68):
            p.box((x,-.607,h),(.582,.038,.026),k.dark)
            for i in (-1,1):
                p.box((x+i*.19,-.634,h),(.194,.024,.034),oak)
                p.roll((x+i*.092,-.641,h),(0,-1,0),[(0,.017),(.006,.016)],k.wood,12,True)
        k.sill(p,x,-.614,.051,.743,.129,.071,k.wood)
    k.finish('street.market.stall',p)


def pole(k):
    p=k.panel('Barber pole')
    x,y=29.027,-.366
    for h in (1.128,2.134):
        p.roll((x,-.044,h),(0,-1,0),[(0,.102),(.057,.112),(.093,.072),(.123,.043),(.322,.036)],k.dark,26,True)
        p.turned((x,y,h-.074),[(.103,0),(.125,.018),(.133,.104),(.114,.136),(.101,.148)],k.steel,32)
    p.turned((x,y,2.19),[(.066,0),(.103,.023),(.111,.081),(.076,.148),(.028,.165)],k.lit,32)
    for i in range(8):
        for j in range(55):
            def xy(f,t):
                a=(i+f)*tau/8+t*3.625*pi
                return x+.109*cos(a),y+.109*sin(a),1.18+t*.89
            a,b=j/55,(j+1)/55
            p.panel([xy(0,a),xy(1,a),xy(1,b),xy(0,b)],(k.ivory,k.red,k.ivory,k.inkblue)[i%4])
    k.finish('street.barber.joinery',p)


def build(k):
    for name,x,w in (('bakery',-.44,5.9),('market',5.63,5.36),('books',-19.51,8.72),
                     ('hotel',25.06,6.9),('barber',31.5,5.08)):
        fascia(k,name,x,w)
    crates(k)
    pole(k)
