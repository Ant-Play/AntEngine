"""Orpheum Theatre. The two entrances and the mechanical box retain their original clearances."""
import bpy
from math import cos,sin,tau,pi
from Buildings import prune


def lights(k):
    o=k.objects['orpheum.marquee']
    # The opal bulbs are separate solids with their own material. Leave every
    # support, suspension cable and element of the lettering intact.
    count=prune(o,lambda name,a,b:name=='Amber lamp filament' and a.z>3.21 and b.z<3.379
                and b.x-a.x<.19 and b.y-a.y<.19)
    if not count:raise ValueError('No lamp bodies in the original soffit')
    p=k.panel('Marquee sockets')
    m=bpy.data.materials
    bronze=m['Patinated bronze']
    gold=m['Brushed champagne brass']
    opal=m['Amber lamp filament']
    for y in (-3.03,-1.07):
        for i in range(-12,13):
            x=i*.35
            p.turned((x,y,3.214),[(.011,.003),(.039,.012),(.06,.03),(.069,.049),(.071,.071),
                                   (.067,.089),(.055,.101),(.037,.119),(.035,.129)],opal,28)
            p.turned((x,y,3.33),[(.037,0),(.049,.006),(.053,.019),(.072,.024),(.083,.034),(.084,.042)],bronze,24)
            p.turned((x,y,3.341),[(.047,0),(.057,.002),(.057,.01),(.048,.012)],gold,24)
        for s in (-1,1):
            p.sweep([(-4.3,y+s*.131,3.357),(4.3,y+s*.131,3.357)],.013,gold,10)
    # Pressed ceiling panels. The dark return around the brass extrusion
    # gives the soffit a visible break at shallow angles.
    for i in range(11):
        x=(i-5)*.786
        k.sill(p,x,-2.047,3.362,.769,1.591,.019,k.green)
        for s in (-1,1):
            p.sweep([(x+s*.368,-2.821,3.351),(x+s*.368,-1.273,3.351)],.009,gold,8)
            p.box((x,-2.047+s*.754,3.344),(.744,.014,.019),gold)
        if i%2==1:
            for j in range(6):
                p.box((x,-2.162+j*.046,3.347),(.423,.019,.016),bronze)
    k.finish('orpheum.marquee',p)


def fluted_sconce(p,k,x,y,z):
    # A fan of cut brass fins in front of stepped opaline glass.
    p.box((x,y,z),(.358,.074,.809),k.green)
    for n in range(-3,4):
        a=x+n*.043
        h=.853-.101*abs(n)
        p.turned((a,y-.059,z-h/2),[(.018,0),(.021,.022),(.021,h-.016),(.019,h)],k.lit,14)
        for b in (-1,1):
            p.turned((a,y-.059,z+b*h/2),[(.021,-.014),(.025,-.008),(.027,.011),(.019,.017)],k.brass,14)
    for b in (-1,1):
        p.box((x,y-.083,z+b*.176),(.387,.015,.023),k.brass)
        k.button(p,x+b*.139,y-.091,z,.009)


def lobby(k):
    p=k.panel('Reeded brass and relief panels')
    m=bpy.data.materials
    enamel=m['Bottle green enamel']
    bronze=m['Patinated bronze']
    velvet=m['Merlot auditorium velvet']
    for s in (-1,1):
        # Side-wall panelling, mitred border and fanlight struts. Each panel runs
        # in the local X direction and is turned as a complete finished assembly.
        start=len(p.vertices)
        for n in range(7):
            u=(n-3)*1.064
            p.box((u,0,.541),(1.028,.026,.909),bronze)
            p.box((u,-.013,.54),(.954,.028,.822),enamel)
            k.trim(p,u,-.036,.545,.975,.837,.066,k.brass,.007)
            for t in (-1,1):
                p.sweep([(u+t*.391,-.034,.158),(u+t*.391,-.034,.926)],.006,k.brass,8)
            p.sweep([(u-.276,-.035,.297),(u,-.035,.684),(u+.276,-.035,.297)],.008,k.brass,7)
        for z,t,h in ((.056,.086,.106),(1.036,.076,.037),(2.926,.041,.056),(2.999,.064,.033)):
            p.box((0,-.028,z),(7.732,t,h),bronze if z<.1 else k.brass)
        p.pose(start,s*5.559,4.04,0,-s*pi/2)
        a=s*2.355
        # A stepped arch above each curtain. Leave the entrance and screen legend clear.
        for j in range(4):
            b=1.24+.041*j
            h=2.806+.066*j
            p.sweep([(a-b,7.814,h-.228),(a-b,7.814,h-.07),(a-b+.127,7.814,h),
                     (a+b-.127,7.814,h),(a+b,7.814,h-.07),(a+b,7.814,h-.228)],.018,k.brass,10)
        for t in (-1,1):
            u=a+t*1.071
            k.sill(p,u,7.877,.115,.237,.293,.212,enamel)
            for line in (-1,0,1):
                p.sweep([(u+.045*line,7.795,.212),(u+.045*line,7.795,2.321)],.014,k.brass,10)
        fluted_sconce(p,k,s*5.151,7.801,1.962)
        # Continuous rail on the outer lobby ceiling. Light falls onto a
        # separate cove instead of an emissive strip facing the viewer.
        for offset,r,mat in ((0,.048,bronze),(.112,.028,k.brass),(.183,.021,k.lit)):
            p.sweep([(s*(5.371-offset),.28,3.393),(s*(5.371-offset),7.241,3.393)],r,mat,12)
        # Fan pleats, gathered above the rear corners.
        for i in range(12):
            x=s*(4.311+.067*i)
            p.turned((x,7.861,2.831),[(.017,0),(.038,.022),(.038,.194),(.028,.226)],velvet,10)
    k.finish('orpheum.lobby',p)


def build(k):
    lights(k)
    lobby(k)
