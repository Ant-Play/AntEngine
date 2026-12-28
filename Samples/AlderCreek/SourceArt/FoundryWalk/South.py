"""Blade signs, mullion returns, thresholds, shop fittings and second-storey bays."""
from math import sin,cos,pi,tau
import bpy
from StreetNeighbours import SHOPS,FRONT


def sign(k,p,j,x):
    # A steel return at the party wall, with a sprung diagonal brace. The
    # horizontal rods carry a double-faced enamel blade over the sidewalk.
    y=-11.537
    z=3.004
    for h in (3.458,3.974):
        p.roll((x,FRONT+.058,h),(0,1,0),[(0,.101),(.089,.101),(.099,.081),(.125,.061)],k.dark,24,True)
        for dx in (-.075,.075):k.button(p,x+dx,FRONT+.147,h,.009,1)
    p.sweep([(x,-12.28,3.458),(x,-11.19,3.458),(x,-11.098,3.455)],.027,k.dark,12)
    p.roll((x,-11.156,3.458),(0,1,0),[(0,.035),(.032,.045),(.062,.044),(.091,.011)],k.brass,21,True)
    p.sweep([(x,-12.277,3.974),(x,-11.228,3.457)],.017,k.dark,12)
    for i in range(3):
        r=.164-.046*i
        yy=-12.08+.293*i
        path=[(x,yy+r*sin(a*tau/36),3.48+r+r*cos(a*tau/36)) for a in range(37)]
        p.sweep(path,.013,k.brass,8)
    for dy in (-.214,.214):
        p.sweep([(x,y+dy,3.315),(x,y+dy,3.482)],.012,k.brass,10)
        p.roll((x,y+dy,3.452),(1,0,0),[(-.047,.03),(.047,.03)],k.steel,14,True)
    p.box((x,y,z),(.078,.699,.699),k.dark)
    for side in (-1,1):
        def pt(a,b):return (x+side*.041,y+side*a,z+b)
        k.quad(p,(512*j,1152,512,512),[pt(-.33,-.33),pt(.33,-.33),pt(.33,.33),pt(-.33,.33)])
        for s in (-1,1):
            p.sweep([pt(.34*s,-.34),pt(.34*s,.34)],.011,k.brass,8)
            p.sweep([pt(-.34,.34*s),pt(.34,.34*s)],.011,k.brass,8)


def sash(k,p,c,w,j,tint):
    # A recessed kick panel, cap extrusion and brass glazing bead.
    low=.47
    for z,depth,h,m in ((.078,.157,.142,tint),(.15,.123,.023,k.dark),(.419,.116,.03,k.brass)):
        k.sill(p,c,-12.38,z,w+.026,depth,h,m)
    for i in (-1,0,1):
        x=c+i*w/3
        p.box((x,-12.402,.28),(w/3-.022,.058,.239),tint)
        k.trim(p,x,-12.358,.277,w/3-.049,.205,.029,k.dark,.011)
        k.trim(p,x,-12.346,.277,w/3-.086,.166,.027,k.brass,.0042)
    for h in (.567,2.201):
        p.box((c,-12.648,h),(w-.147,.03,.024),k.brass)
    for s in (-1,1):
        x=c+s*(w*.5-.086)
        p.box((x,-12.651,1.386),(.023,.028,1.657),k.brass)
        # The partly exposed side returns were left open at oblique angles.
        x=c+s*(w*.5-.045)
        p.box((x,-12.572,1.375),(.028,.239,1.702),tint)
    # Stepped liner catches the light behind the stock. Opaque timber
    # returns and jewellery rails stay behind the original glass.
    liner=(k.wood,k.ivory,k.green,k.wood)[j]
    for i in range(11):
        a=c+(.5-(i+.5)/11)*(w-.149)
        p.box((a,-13.551,1.368),((w-.149)/11-.008,.052,1.64),liner)
        if i%3==1:
            p.box((a,-13.519,1.377),(.017,.02,1.61),k.brass)
    if j<2:
        for i in range(3):
            h=.76+.43*i
            for s in (-1,1):
                a=c+s*(w*.5-.373)
                p.sweep([(a,-13.516,h-.158),(a,-13.134,h-.028)],.014,k.brass,10)
                p.box((a,-13.331,h-.034),(.047,.437,.017),k.dark)
        # Frosted channel, under the upper shelf and in front of the bottles.
        for h in (1.155,1.585):
            k.sill(p,c,-12.953,h,w-.548,.082,.04,k.dark)
            k.sill(p,c,-12.951,h-.021,w-.606,.063,.019,k.lit)
    if j==2:
        # Safe-deposit drawers behind the original strongbox.
        for row in range(4):
            for col in range(8):
                x=c+(col-3.5)*.294
                z=1.126+row*.237
                p.box((x,-13.485,z),(.285,.063,.229),tint)
                p.box((x,-13.449,z+.026),(.149,.014,.073),k.brass)
                p.box((x,-13.439,z+.026),(.116,.009,.046),k.ivory)
                p.roll((x,-13.449,z-.054),(0,1,0),[(0,.019),(.029,.024)],k.brass,14,True)
    if j==3:
        # A pleated gauze curtain behind the writing table.
        for s in (-1,1):
            def at(u,v):
                return (c+s*(w*.47-u*(.27+.143*v)), -13.489+.022*sin(29*u+v), .563+v*1.534+.017*cos(u*33)*(1-v))
            for i in range(36):
                a,b=i/36,(i+1)/36
                p.panel([at(a,0),at(b,0),at(b,1),at(a,1)][::s],k.paper)


def build(k):
    k.printed('district')
    for j,store in enumerate(SHOPS):
        key='district.south.'+store.key
        x=store.x
        w=store.width
        p=k.panel('Shopfront')
        tint=bpy.data.materials[store.title+' window paint']
        stone=bpy.data.materials[store.title+' cut stone and sill']
        sign(k,p,j,x+(-1 if j<2 else 1)*(w*.5-.32))
        for s in (-1,1):
            sash(k,p,x+s*(w*.25+.18),w*.5-1.42,j,tint)
            # Cabinet bases and cap mouldings continue around each pier.
            a=x+s*(w*.5-.22)
            for z,d,h,t,m in ((.129,.33,.244,.233,stone),(.291,.31,.063,.238,tint),
                               (.347,.272,.044,.223,k.brass),(2.467,.287,.093,.232,tint),
                               (2.582,.323,.082,.253,stone),(2.643,.378,.044,.316,k.brass)):
                k.sill(p,a,-12.402,z,d,t,h,m)
            for u in (-.054,0,.054):
                p.sweep([(a+u,-12.334,.378),(a+u,-12.324,.474),(a+u,-12.324,2.281),(a+u,-12.335,2.44)],.018,stone if j==2 else tint,10)
        for h,d,t,m in ((3.667,.158,.074,tint),(3.732,.284,.055,stone),(3.759,.31,.011,k.brass)):
            k.sill(p,x,-12.405,h,w-.038,d,t,m)
        # Marquetry at the entry. All rails remain inside the existing reveal.
        for h in (.182,.277,.378,.473,.568,.679):
            p.box((x,-12.655,h),(.93,.018,.013),k.brass)
        for s in (-1,1):
            p.box((x+s*.488,-12.638,.428),(.037,.022,.588),k.dark)
        k.sill(p,x,-12.343,.048,1.14,.256,.03,k.brass)
        for i in range(6):p.box((x,-12.404+.028*i,.065),(1.094,.006,.006),k.dark)
        k.finish(key+'.trim',p)
