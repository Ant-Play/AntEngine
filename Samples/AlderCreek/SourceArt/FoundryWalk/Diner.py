"""Pressed-metal panels, ticket rail, street-facing heat registers and dining-room picture lights."""
from math import sin,cos,pi,tau
import bpy


def poster(k,p,j,y):
    x=-5.182
    z=2.079
    w,h=.855,1.123
    p.box((x,y,z),(.082,w+.099,h+.099),k.wood)
    p.box((x+.046,y,z),(.036,w+.065,h+.065),k.ivory)
    def at(u,v):return (x+.067,y+u,z+v)
    k.quad(p,(j*512,0,512,682),[at(-w/2,-h/2),at(w/2,-h/2),at(w/2,h/2),at(-w/2,h/2)])
    for side in (-1,1):
        a=side*(w+.072)*.5
        b=side*(h+.072)*.5
        p.sweep([at(a,-.613),at(a,.613)],.018,k.brass,9)
        p.sweep([at(-.467,b),at(.467,b)],.018,k.brass,9)


def light(k,p,y):
    # Rotated reflectors wash the picture wall rather than the customer's face.
    x=-4.874
    z=3.081
    for s in (-1,1):
        p.sweep([(-5.217,y+s*.266,z+.073),(x-.024,y+s*.266,z+.064),(x,y+s*.266,z+.047),
                 (x,y+s*.266,z)],.012,k.brass,12)
        p.roll((x,y+s*.412,z),(0,s,0),[(-.006,.05),(0,.062),(.019,.065),(.031,.05)],k.brass,24,True)
    p.roll((x,y,z),(0,1,0),[(-.408,.034),(.408,.034)],k.lit,24,True)
    for j in range(17):
        def at(t,s):
            a=-.473+3.947*t/17
            return x+.063*cos(a),y+s*.415,z+.063*sin(a)
        p.panel([at(j,-1),at(j,1),at(j+1,1),at(j+1,-1)],k.green)
    for i in (0,17):p.sweep([at(i,-1),at(i,1)],.006,k.steel,8)


def heater(p,k,x):
    # Air return set in the enamel apron under each large picture window.
    k.sill(p,x,.231,.471,2.041,.121,.657,k.green)
    p.box((x,.293,.491),(1.936,.014,.491),k.dark)
    k.trim(p,x,.312,.491,1.938,.518,.068,k.steel,.014)
    for i in range(13):
        h=.283+i*.034
        p.sweep([(x-.932,.301,h),(x-.909,.319,h),(x+.909,.319,h),(x+.932,.301,h)],.007,k.steel,8)
    for j in (-1,1):
        p.box((x+j*.71,.317,.492),(.027,.031,.448),k.green)
        for z in (.319,.661):k.button(p,x+j*.71,.331,z,.008,1)
    k.sill(p,x,.236,.827,2.108,.156,.044,k.steel)


def pass_rail(k,p):
    # Counter-side foot rail on continuous floor brackets.
    axis=2.532
    for y in (1.478,2.878,4.084,5.326,6.762):
        p.roll((2.617,y,.255),(-1,0,0),[(0,.053),(.04,.053),(.046,.027),(.109,.021)],k.steel,22,True)
        p.sweep([(2.59,y,.148),(axis,y,.24)],.013,k.brass,12)
        p.roll((axis,y,.256),(0,1,0),[(-.024,.031),(-.015,.035),(.015,.035),(.024,.031)],k.brass,24,True)
    p.roll((axis,4.12,.256),(0,1,0),[(-2.714,.018),(-2.7,.026),(2.7,.026),(2.714,.018)],k.steel,28,True)
    # Serrated check rail on the back bar, below the illuminated shelf.
    p.box((5.057,3.942,1.775),(.051,4.844,.063),k.steel)
    for j in (1,3,6,7,11,16):
        y=1.625+j*.225
        h=.152+(j%3)*.053
        p.roll((5.017,y,1.755),(0,1,0),[(-.038,.021),(.038,.021)],k.red,14,True)
        def at(u,t):return 5.012-.014*t-.029*t*t,y+u,1.753-t*h
        for i in range(7):
            a,b=i/7,(i+1)/7
            p.panel([at(-.046,a),at(.046,a),at(.046,b),at(-.046,b)],k.paper)
        for i in range(6):
            a=i*.088+.185
            u,v,w=at(0,a)
            p.box((u-.003,v,w),(.002,.063-.005*(i%3),.003),k.inkblue)


def build(k):
    k.printed('cafe')
    p=k.panel('Wall frames')
    for j,y in enumerate((.953,7.238)):poster(k,p,j+2,y)
    for y in (1.58,4.08,6.58):light(k,p,y)
    for h,m,r in ((1.221,k.green,.024),(1.243,k.brass,.012),(3.039,k.brass,.018)):
        p.sweep([(-5.194,.287,h),(-5.194,7.73,h)],r,m,12)
    k.finish('redbird.panorama',p)
    p=k.panel('Window registers')
    for s in (-1,1):
        heater(p,k,s*2.434)
        for j in range(5):
            x=s*(1.181+j*.899)
            p.box((x,.208,2.966),(.844,.036,.573),k.green)
            k.trim(p,x,.231,2.966,.749,.481,.113,k.brass,.008)
            k.trim(p,x,.228,2.966,.708,.443,.091,k.steel,.004)
            for u in (-1,1):
                for v in (-1,1):k.button(p,x+u*.381,.229,2.966+v*.24,.006,1)
    # Delivery door jambs and a brushed sill. Keep the full door swing empty.
    for s in (-1,1):
        x=2.327+.776*s
        p.box((x,7.797,1.19),(.084,.031,2.183),k.dark)
        for z in (.172,.919,1.928,2.198):k.button(p,x,7.777,z,.012)
    p.box((2.327,7.765,.007),(1.49,.141,.014),k.steel)
    p.box((2.327,7.809,2.251),(1.68,.096,.078),k.green)
    # A recessed, bevelled mat, aligned with the inner side of the opening.
    k.sill(p,2.327,7.331,.006,1.386,.637,.011,k.dark)
    for j in range(14):
        p.box((2.327,7.053+j*.043,.013),(1.319,.009,.004),k.steel)
    k.finish('redbird.shell',p)
    p=k.panel('Foot rail')
    pass_rail(k,p)
    k.finish('redbird.bar',p)
