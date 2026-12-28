"""Street-level detail. The roof rack is fitted to the existing coupe's drip rail."""
from Fabrication import Draw, sin, cos, pi, tau, sqrt, samples, arc, random
from RoadProfile import road_z
from RunningGear import TRACK
from Coupe import rounded


def luggage(col,f):
    p=Draw("Coachbuilt carrier and weekend luggage","motors.luggage",.327)
    leather=f.scanned("Cognac hide","leather",(.659,.357,.177))
    binding=f.scanned("Leather piping","leather",(.326,.148,.068))
    cotton=f.scanned("Canvas roll","fabric",(.277,.355,.252))
    polish=f.scanned("Plated carrier","nickel",(.693,.737,.757))
    # Hardtop position and crown, matched at the rubber feet rather than the rail ends.
    for t in (.136,.858):
        u=.946
        x=(-1.012-.052*(1-u*u))*(1.-t)+(.201+.088*(1-u*u))*t
        y=u*(.642+.018*sin(t*pi))
        h=1.292+.0495*(1-u*u)+.034*sin(pi*t)-.011*(1-t)
        p.tube([(x,-.676,1.424),(x,.676,1.424)],.017,polish,14)
        for s in (-1,1):
            p.box((x,s*y,h+.008),(.132,.078,.021),f.black)
            p.bar((x,s*y,h+.014),(x,s*.527,1.421),.109,.028,polish)
            p.tube([(x,s*.618,h+.032),(x,s*.681,h+.017),(x,s*.698,h-.048),
                    (x,s*.681,h-.059)],.008,f.iron,9)
            p.bolt((x,s*.682,h+.019),f.brass,.015,(0,s,0))
            p.tube([(x,s*.613,1.405),(x,s*.642,1.486),(x,s*.635,1.531)],.013,polish,10)
    for y in samples(-.559,.559,10):
        p.box((-.416,y,1.449),(1.264,.072,.021),f.wood)
        for x in (-.852,.035):
            p.bolt((x,y,1.459),polish,.006,(0,0,1))
    for z,r in [(1.456,.011),(1.526,.014)]:
        a=[(x-.416,y,z)for x,y in rounded(1.372,1.278,.151,12)]
        p.tube(a+[a[0]],r,polish,12)
    # Curled corners, pressed flange, leather welt and two real tie downs.
    cx,cy=-.527,.152
    def loop(w,h,z):return [(cx+u,cy+v,z)for u,v in rounded(w,h,.041,8)]
    base=loop(.927,.526,1.461)
    p.panel(base[::-1],leather)
    for w,h,z,m in ((.949,.548,1.473,leather),(.955,.554,1.597,leather),(.966,.565,1.608,binding),
                    (.963,.562,1.625,binding),(.959,.558,1.68,leather),(.924,.523,1.703,leather)):
        up=loop(w,h,z)
        for i in range(len(up)):
            p.panel([base[i-1],base[i],up[i],up[i-1]],m)
        base=up
    p.panel(base,leather)
    for z in (1.49,1.675):
        a=loop(.955,.555,z)
        p.tube(a+[a[0]],.004,binding,7)
    for s in (-1,1):
        for q in (-1,1):
            x=cx+.418*q
            y=cy+.285*s
            p.box((x,y,1.609),(.057,.012,.069),f.brass)
            p.bolt((x,y+.006*s,1.615),f.iron,.006,(0,s,0))
        p.tube([(cx-.103,cy+.281*s,1.57),(cx-.09,cy+.318*s,1.593),
                (cx+.091,cy+.318*s,1.593),(cx+.104,cy+.281*s,1.568)],.012,binding)
        p.label('S I E R R A',(cx,cy+.281*s,1.652),.179,f.porcelain,(0,s))
    p.roll((-.392,-.361,1.598),(1,0,0),[(-.536,.113),(-.511,.134),(-.398,.145),(-.362,.131),
                 (-.314,.137),(-.11,.14),(.252,.135),(.345,.132),(.379,.124),(.473,.145),(.522,.126)],cotton,46,True)
    for q in (-.787,-.119):
        loop=[(-.572,1.439),(-.556,1.522),(-.499,1.667),(-.445,1.72),(-.358,1.739),(-.099,1.715),
              (.398,1.714),(.441,1.68),(.512,1.439)]
        for a,b in zip(loop,loop[1:]):
            p.bar((q,*a),(q,*b),.039,.008,binding,(0,0,1))
        p.box((q,.153,1.72),(.058,.072,.011),f.brass)
        p.box((q,.153,1.73),(.043,.052,.011),binding)
    x=.44
    y=-4.08
    l,r=road_z(y-TRACK),road_z(y+TRACK)
    slope=(r-l)/(2*TRACK)
    p.vertices=[(x-u,y-v,(l+r)*.5-.008+z-slope*v) for u,v,z in p.vertices]
    p.finish_asset(col,bevel=.0013)


def curbside(col,f):
    p=Draw("Tarmac stitches and gutter castings","wayside.gutter",.72)
    gravel=f.scanned("Weathered edge","concrete",(.412,.397,.341))
    tar=f.scanned("Tar binder","coal",(.063,.053,.042))
    rng=random.Random(9597)
    U=rng.uniform
    # Gutter panels meet the crown even where the camber varies.
    for y,d in [(-3.008,-1),(-9.888,1)]:
        for i in range(36):
            x=-24.95+i*1.662
            yy=y+d*.166
            p.panel([(u,v,road_z(v)+.0026)for u,v in [(x,y),(x+1.655,y),(x+1.655,yy),(x,yy)]][::d],gravel)
        for k in range(13):
            x=-23.3+4.32*k+U(-.51,.51)
            yy=y+d*U(.212,.404)
            pts=[(x,yy)]
            for j in range(rng.randint(7,18)):
                u,v=pts[-1]
                pts.append((u+U(.051,.242),v+d*U(-.012,.074)))
            for j in range(1,len(pts)):
                a,b=pts[j-1],pts[j]
                if (a[0]+1)%8<.26:continue
                p.panel([(x0,v0+t,road_z(v0+t)+.0021)for (x0,v0),t in
                         ((a,0),(b,0),(b,U(.006,.03)),(a,.013))],tar)
        for i in range(251):
            x=U(-24.,34.)
            yy=y+d*U(.05,.63)
            h=.005+rng.random()**4*.011
            p.oval((x,yy,road_z(yy)+.002),(h*2.1,h,h*.64),rng.choice((gravel,tar,f.oxidized)),4,6)
    # Repaired utility sawcuts with separately dressed joints and perpendicular
    # witness marks. Keep them clear of the flange running faces.
    for x,y,to in ((-16.43,-3.13,-5.65),(-2.81,-3.16,-5.481),(11.26,-3.17,-4.86),
                   (22.841,-9.787,-7.32),(3.784,-9.731,-7.795)):
        for s in (-1,1):
            a=x+.315*s
            prev=a
            for k in range(17):
                now=a+U(-.009,.012)
                v0=y+(to-y)*(k/17)
                v1=y+(to-y)*((k+1)/17)
                p.panel([(u,v,road_z(v)+.002)for u,v in [(prev,v0),(prev+.018,v0),(now+.019,v1),(now,v1)]][::(1 if y<to else -1)],tar)
                prev=now
        p.box((x,to,road_z(to)+.0021),(.656,.022,.002),tar)
    p.finish_asset(col)


def rack(col,f):
    p=Draw("Salt finish and town handbills","notice.news",.254)
    paper=f.pigment("Newsprint",(.646,.557,.391),.87,both=True)
    # Old printed bills pasted onto existing sign posts and parking meter stems.
    for x,z,word in ((-7.9,1.836,'DANCE'),(7.48,1.473,'JAZZ'),(19.90,1.712,'FAIR')):
        center=-2.30
        p.sheet(samples(-.97,.97,14),[0,1],
                lambda a,t:(x+.092*sin(a),center-.092*cos(a),z-.128+.256*t+.006*sin(a*6)*t),
                (0,-1,0),paper)
        def mark(u,v):
            return (x+.094*sin(u/.092),center-.094*cos(u/.092),z+v+.038)
        p.letters(word,.126,mark,f.wine)
        for i in range(6):
            p.tube([(x+.094*sin(a),center-.094*cos(a),z-.007-i*.012)
                    for a in samples(-.61,.61 if i<5 else .31,10)],.0016,f.dark,5)
    p.finish_asset(col)


def build(export,finishes):
    luggage(export,finishes)
    curbside(export,finishes)
    rack(export,finishes)

