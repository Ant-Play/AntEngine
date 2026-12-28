"""Curved glazing, signage, movable-blind hardware and the few things left outside after closing."""
import math,random
from Fabrication import Draw,sin,cos,samples,arc,pi,tau

def diner(col,f):
    p=Draw("Redbird floating glass and fittings","glass.diner",.527)
    red=f.pigment("Ruby gas",(.641,.049,.022),.252,.045,(2.325,.14,.027))
    vanilla=f.pigment("Cream gas",(.702,.603,.386),.372,.027,(.69,.542,.263))
    cotton=f.scanned('Check linen','fabric',(.753,.61,.353),both=True)
    cherries=f.scanned('Cherry stripe','fabric',(.413,.071,.036),both=True)
    for j,cx in enumerate((10.96,17.04)):
        left=cx-2.28
        # The actual shopfront consists of 32 planar glazing panels. Evaluate
        # their chord instead of the analytic curve to keep the decal off the pane.
        def glass(x):
            q=(x-left)*32/4.56
            i=math.floor(q)
            return -.051-.21*((1-q+i)*sin(pi*i/32)+(q-i)*sin(pi*(i+1)/32))
        for k in range(4):
            mid=left+(k+.5)*1.14
            a,b=mid-.533,mid+.533
            for z in (1.156,1.171,2.159):
                p.tube([(x,glass(x)-.006,z) for x in samples(a,b,12)],.0025 if z==1.156 else .0017,f.brass,6)
            # Blinds hang on the inside. Front and rear draw cords carry the slats.
            height=(6,5,3,2,2,3,4,6)[k+j*4]
            c=glass(mid)+.114
            p.box((mid,c,2.364),(1.089,.094,.088),f.wood)
            for r in range(height):
                z=2.309-.047*r
                for h,m in ((.029,f.porcelain),(-.029,f.cream)):
                    p.panel([(a,c,z),(b,c,z),(b,c+h,z-.012),(a,c+h,z-.012)][::(1 if h>0 else -1)],m)
            for x in (mid-.375,mid+.375):
                for fwd in (-.032,.032):
                    p.tube([(x,c+fwd,2.329),(x,c+fwd,z-.048)],.0032,f.wood,6)
            p.box((mid,c,z-.042),(1.057,.071,.018),f.wood)
            if k not in ((0,1) if not j else (2,3)):continue
            # Half curtains hang behind the glazing, above the sills.
            p.tube([(a,c+.027,1.369),(b,c+.027,1.369)],.0072,f.brass,8)
            count=72
            def hem(t,v):
                a1=t*24*pi+.21*sin(t*8*pi)
                return a+(b-a)*t,c+.027+.022*cos(a1)+.006*sin(a1*2),1.358-(.322+.011*sin(t*pi*6))*v
            for n in range(count):
                u=n/count;t=(n+1)/count
                for v0,v1 in ((0,.048),(.048,.899),(.899,.948),(.948,1.)):
                    p.panel([hem(u,v0),hem(t,v0),hem(t,v1),hem(u,v1)],cherries if n%12<2 or v0==.899 else cotton)
        for k,words in enumerate((('COFFEE','PIES'),('MALTS','BURGERS'))[j]):
            x=left+(k+.5+2*j)*1.14
            p.letters(words,.622,lambda u,v:(x+u,glass(x+u)-.009,1.669+v),f.letters)
        # Neoprene gaskets and anchor shoes on the rear of the curved sill.
        for x in samples(left,left+4.56,5):
            p.box((x,glass(x),.989),(.049,.071,.078),f.iron)
    x=15.323
    for u in (-.308,.308):
        p.tube([(x+u,.037,2.377),(x+u,-.029,2.075)],.0055,f.iron,7)
    p.box((x,-.044,1.92),(.846,.062,.338),f.dark)
    p.label("O P E N",(x,-.091,1.931),.659,red,stretch=1.034)
    for sign in (-1,1):
        p.tube([(x-.368,-.088,1.921+sign*.126),(x+.368,-.088,1.921+sign*.126)],.007,vanilla,9)
    # Kick plates and the moulded toe rail where splash water and grit collect.
    for x in (10.96,17.04):
        p.box((x,-.096,.123),(4.622,.074,.136),f.dark)
        p.box((x,-.129,.184),(4.646,.024,.032),f.zinc)
        for i in range(9):
            xx=x+(i-4)*.514
            p.bolt((xx,-.141,.128),f.brass,.012)
    p.finish_asset(col)


def trade(col,f):
    p=Draw("Valley Market end of day crate tags","trade.handbills",.237)
    ink=f.pigment("Handbill ink",(.064,.046,.024),.81)
    stock=f.pigment("Receipt stock",(.624,.54,.361),.751,both=True)
    brass=f.brass
    for x,h,word,price,n in ((3.57,.972,"APPLES","39c",1),(4.279,.986,"PEARS","45c",-1),(7.455,.972,"BANANAS","25c",1)):
        y=-.623
        p.bar((x,y,h-.102),(x+.016*n,y-.018,h+.231),.014,.011,brass)
        p.box((x,y-.031,h+.184),(.263,.019,.161),ink)
        p.label(word,(x,y-.045,h+.211),.169,f.letters)
        p.label(price,(x,y-.046,h+.148),.082,f.chalk,stretch=.867)
        for s in (-1,1):p.bolt((x+.105*s,y-.044,h+.189),brass,.0037)
    # Retain the glazed market door. Fill only the unoccupied pane with a cork board.
    x,y=5.146,-.083
    p.box((x,y,1.532),(.597,.049,.953),f.wood)
    for a in (-1,1):
        p.box((x+a*.306,y-.019,1.532),(.026,.043,1.023),f.iron)
        p.box((x,y-.021,1.532+a*.489),(.626,.043,.032),f.iron)
    p.label("LOCAL NOTICES",(x,y-.03,1.937),.501,f.porcelain)
    rng=random.Random(551)
    for i in range(6):
        xx=x+.131*(2*(i%2)-1)+rng.uniform(-.009,.009)
        z=1.746-.259*(i//2)+rng.uniform(-.012,.012)
        sheet=stock if i in (0,3,4) else f.cream
        p.box((xx,y-.036,z),(.233,.006,.225),sheet)
        p.bolt((xx,y-.041,z+.093),f.wine,.005)
        p.label(('SUNDAY','RIDE','FOUND','PICNIC','MUSIC','FOR SALE')[i],(xx,y-.044,z+.044),.15,ink)
        for j in range(6):
            w=.188*rng.uniform(.61,1)
            p.box((xx-.094+.5*w,y-.043,z-.008-.013*j),(w,.0025,.0038),ink)
    p.finish_asset(col)

def build(export,f):
    diner(export,f)
    trade(export,f)

