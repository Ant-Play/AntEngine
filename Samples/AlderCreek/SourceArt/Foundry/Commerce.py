"""North shopfronts. Structure is attached at the existing masonry piers and kept above the walk."""
import math
from Fabrication import Draw, cos, sin, pi, tau, samples, arc, random


def railing(p, f, x0, x1, front, z, ornate):
    width=x1-x0
    side=(x1+x0)*.5
    for dz,d,h in [(0,.126,.125),(.142,.045,.052),(.72,.035,.046),(.93,.054,.068),(1.0,.137,.053)]:
        p.box((side,front,z+dz),(width,d,h),f.green if dz==1.0 else f.iron)
    bays=round(width/1.62)
    for j in range(bays+1):
        x=x0+j*width/bays
        p.box((x,front,z+.468),(.074,.082,1.04),f.dark)
        p.box((x,front,z+.972),(.121,.107,.082),f.brass)
        if j==bays:break
        span=width/bays
        for k in range(11):
            u=x+span*(k+1)/12
            p.box((u,front,z+.463),(.019,.023,.882),f.iron)
        if ornate:
            for k in range(4):
                u=x+span*(k+.5)/4
                p.tube([(u+.087*cos(t),front-.016,z+.825+.080*sin(t))for t in arc(16)],.009,f.iron,6)
            for sign in (-1,1):
                p.tube([(x+span*.5+sign*(.062+.119*(1-t/7)*cos(t)),front-.026,
                         z+.436+.189*(1-t/7)*sin(t))for t in samples(-1.56,6.2,26)],.011,f.brass,7)


def arcade(p,f,x0,x1,z,depth,roof,posts=4):
    """Cantilevered balcony. No new pole across the playable public footpath."""
    front=-depth
    w=x1-x0
    c=(x0+x1)/2
    p.box((c,front*.5,z-.063),(w,depth+.04,.12),f.wood)
    for k in range(13):
        p.box((c,front*(k+.5)/13,z+.006),(w-.045,depth/13-.005,.026),f.wood)
    for k in range(round(w/.4)+1):
        x=x0+.06+k*(w-.12)/round(w/.4)
        p.box((x,front*.5,z-.151),(.082,depth+.109,.135),f.dark)
    for shift,dz,h,mat in [(0,-.082,.194,f.green),(-.025,.025,.063,f.cream),(-.03,-.191,.031,f.brass)]:
        p.box((c,front+shift,z+dz),(w+.067,.084,h),mat)
    for idx,x in enumerate(samples(x0+.061,x1-.061,posts-1)):
        p.box((x,front+.091,(z+roof)*.5),(.136,.136,roof-z),f.green)
        for dz,b in [(.097,.23),(.244,.18),(roof-z-.173,.195),(roof-z-.078,.224)]:
            p.box((x,front+.091,z+dz),(b,b,.116),f.cream)
        p.box((x,-.124,z-.42),(.113,.212,.65),f.iron)
        p.bar((x,-.159,z-.708),(x,front+.095,z-.139),.074,.065,f.iron)
        for sign in (-1,1):
            if not(0<=idx+sign<posts):continue
            p.tube([(x+sign*(.481-.44*cos(t)),front+.091,roof-.551+.44*sin(t))
                    for t in samples(.0,pi*.5,15)],.042,f.green,8)
            p.bar((x,front+.091,roof-.591),(x+sign*.495,front+.091,roof-.067),.04,.051,f.cream)
    railing(p,f,x0+.041,x1-.041,front+.104,z+.043,True)
    for x in (x0+.067,x1-.067):
        for zz in (z+.13,z+1.019):
            p.box((x,front*.5,zz),(.061,depth,.054),f.iron)
        for y in samples(front+.2,-.135,9):
            p.box((x,y,z+.551),(.021,.021,.88),f.iron)
    p.bar((x0-.104,front-.108,roof),(x1+.104,front-.108,roof),.176,.143,f.dark)
    p.box((c,front-.174,roof-.031),(w+.242,.071,.042),f.brass)
    p.box((c,front-.175,roof+.07),(w+.258,.078,.058),f.cream)
    for x in samples(x0,x1,round(w/.162)):
        p.bar((x,front-.195,roof+.149),(x,.13,roof+.382),.043,.173,f.zinc,(1,0,0))
        p.bar((x,front-.195,roof+.165),(x,.13,roof+.399),.062,.013,f.iron,(1,0,0))
    for x in samples(x0+.18,x1-.18,round(w/.56)):
        p.box((x,front-.129,roof-.062),(.095,.262,.152),f.green)


def market(export,f):
    p=Draw("Valley Market upper gallery","market.gallery",1.37)
    arcade(p,f,2.871,8.427,4.192,1.416,6.125)
    # A grocer's projecting blade, open lip on both faces and individually riveted straps.
    x=8.315
    y=-1.727
    z=4.2
    for h in (3.32,5.58):
        p.bar((x,-.062,h),(x,-2.831,h),.052,.079,f.iron)
        p.bar((x,-.081,h+.359),(x,-1.153,h),.046,.049,f.iron)
    p.box((x,y-.399,z),(.156,1.066,2.387),f.wine)
    for sign in (-1,1):
        a=x+sign*.084
        for yy in (-1.59,-2.662):
            p.box((a,yy,z),(.033,.033,2.377),f.brass)
        p.box((a,-2.126,z),(.021,.994,2.31),f.green)
        for i,c in enumerate("MARKET"):
            p.label(c,(x+sign*.104,-2.126,4.921-i*.308),.184 if c!='M' else .26,f.letters,(sign,0),stretch=.93)
        for h in (3.119,5.277):
            p.box((a,-2.126,h),(.039,.971,.034),f.cream)
        for j in range(8):
            for yy in (-2.541,-1.711):
                p.bolt((x+sign*.099,yy,3.26+.266*j),f.brass,.013,(sign,0,0))
    # A round orange fruit emblem carried on the end of the folded sign.
    orange=f.pigment("Orange enamel",(.891,.224,.017),.35,.14)
    center=(x,-2.505,5.486)
    p.roll(center,(1,0,0),[(-.107,.385),(-.083,.434),(.083,.434),(.107,.385)],f.dark,56,True)
    for sign in (-1,1):
        p.roll(center,(sign,0,0),[(.108,.38),(.129,.374)],orange,56,True)
        p.label("Fresh",(x+sign*.136,-2.505,5.474),.627,f.letters,(sign,0),True)
        p.oval((x+sign*.139,-2.353,5.861),(.021,.135,.058),f.green,6,16)
    p.finish_asset(export)

    p=Draw("Grocery roof and cornice","market.roof",2.35)
    p.box((5.61,.18,7.678),(5.93,.46,.485),f.oxidized)
    for z,thick,depth,mat in [(7.499,.059,.675,f.iron),(7.689,.057,.692,f.cream),
                             (7.796,.086,.823,f.green),(7.892,.115,.917,f.dark),(7.961,.032,1.027,f.zinc)]:
        p.box((5.61,.02,z),(6.014,depth,thick),mat)
    for x in samples(2.911,8.307,16):
        p.box((x,-.237,7.585),(.16,.241,.191),f.cream)
        p.bar((x,-.135,7.402),(x,-.342,7.667),.079,.109,f.green,(1,0,0))
    # A stepped end wall, overlapping deep stone caps with oxidized flashing.
    for x in (3.094,8.13):
        for z,w,d,h,mat in [(7.756,.447,.56,1.104,f.cream),(8.123,.496,.615,.127,f.green),
                              (8.29,.603,.636,.087,f.cream),(8.357,.647,.701,.048,f.zinc)]:
            p.box((x,.15,z),(w,d,h),mat)
    p.box((5.61,.196,8.157),(4.578,.267,.742),f.green)
    p.box((5.61,.058,8.211),(4.408,.05,.494),f.dark)
    p.label("A L D E R   T R A D I N G   C O",(5.61,.025,8.2),3.848,f.chalk,stretch=1.17)
    p.box((5.61,.148,8.537),(4.657,.53,.071),f.zinc)
    p.finish_asset(export)


def bread(export,f):
    p=Draw("Marigold curved gable and bakehouse","bread.belfry",1.53)
    x=-.44
    # Stucco cap with timber shoulders and a contrasting curved stone surround.
    def cap(q):
        return 6.745+.213*(1-q*q)+1.071*max(0,1-(1.409*q)**2)**1.58
    curve=[(x+2.97*t,cap(t))for t in samples(-1,1,64)]
    p.emboss([(x-2.97,6.58),(x+2.97,6.58),*reversed(curve)],-.071,.393,f.cream)
    for dy,h,r,material in [(-.084,0,.083,f.oxidized),(-.074,.071,.082,f.porcelain),(-.112,-.127,.023,f.oxidized)]:
        p.tube([(a,dy,z+h)for a,z in curve],r,material,12)
    p.label("Marigold",(x,-.091,7.239),2.185,f.wine,script=True)
    p.label("B R E A D   A N D   P A S T R Y",(x,-.09,6.891),2.426,f.dark)
    for s in (-1,1):
        for h in (6.633,6.82):
            p.box((x+2.757*s,-.078,h),(.625,.154,.148),f.oxidized)
        p.turned((x+2.757*s,.0,6.87),[(.12,0),(.112,.15),(.164,.247),(.113,.376),(.024,.452)],f.cream,26)
    for j in range(3):
        cx=x+(j-1)*6.32/3
        for end in (-1,1):
            xx=cx+end*.719
            p.box((xx,-.177,4.912),(.143,.112,1.74),f.oxidized)
            for t in range(23):
                p.bar((xx-.085,-.216,4.105+.074*t),(xx+.085,-.216,4.105+.074*t),.041,.071,f.wine)
        p.box((cx,-.169,5.888),(1.81,.238,.145),f.cream)
        p.box((cx,-.228,5.963),(1.973,.304,.066),f.oxidized)
        p.box((cx,-.243,4.109),(1.54,.408,.191),f.green)
        for level in (4.059,4.207):p.box((cx,-.451,level),(1.589,.034,.03),f.cream)
        for t in range(10):p.bolt((cx-.689+.153*t,-.451,4.154),f.brass)
        for off in (-.41,.41):
            p.bar((cx+off,-.121,3.874),(cx+off,-.389,4.06),.044,.045,f.iron)
    # Flour mill-inspired projecting sign with an open outline and stalks of wheat.
    a=-3.324
    for h in (3.058,4.883):
        p.box((a,-.934,h),(.083,1.936,.067),f.iron)
        p.bar((a,-1.671,h),(a,-.1,h+.385),.041,.041,f.iron)
    center=(a,-1.237,3.994)
    p.roll(center,(1,0,0),[(-.077,.728),(-.056,.795),(.056,.795),(.077,.728)],f.wine,70,True)
    for side in (-1,1):
        p.roll(center,(side,0,0),[(.078,.707),(.094,.687)],f.porcelain,66,True)
        p.label("Bakery",(a+.104*side,-1.237,3.983),1.18,f.wine,(side,0),True)
        p.label("SINCE  1924",(a+.104*side,-1.237,3.705),.667,f.dark,(side,0))
        for t in range(3):
            y=-1.237+(t-1)*.132
            p.tube([(a+.109*side,y,4.195),(a+.109*side,y,4.49)],.011,f.oxidized,7)
            for j in range(4):
                for u in (-1,1):
                    h=4.274+j*.053
                    p.bar((a+.111*side,y,h),(a+.111*side,y+.05*u,h+.052),.029,.023,f.brass,(1,0,0))
    p.finish_asset(export)


def hotel(export,f):
    p=Draw("Cedar House sleeping veranda","cedar.walk",1.84)
    arcade(p,f,21.57,28.57,4.14,1.652,6.212,5)
    # A second, narrower walk and fire ladder return around the corner.
    p.box((25.1,-.592,6.421),(6.889,1.245,.108),f.wood)
    railing(p,f,21.685,28.508,-1.173,6.471,False)
    for x in samples(21.74,28.45,5):
        p.bar((x,-.14,6.042),(x,-1.119,6.383),.076,.078,f.iron)
    for x in (21.733,22.18):
        p.tube([(x,-1.342,4.223),(x,-1.342,7.77),(x,-1.222,7.914),(x,-1.017,7.914)],.023,f.iron,12)
    for z in samples(4.45,7.672,12):
        p.tube([(21.703,-1.338,z),(22.211,-1.338,z)],.014,f.zinc,9)
    for x in (21.67,28.503):
        for z in (6.567,7.456):
            p.box((x,-.555,z),(.056,1.176,.043),f.iron)
    p.finish_asset(export)

    p=Draw("Cedar House ridge bell and timber curb","cedar.cupola",1.69)
    x,y=23.45,1.17
    # Separate feet, flared metal skirt, cross braced timber frame and a cast bell.
    for a in (-1,1):
        for b in (-1,1):
            p.box((x+a*.91,y+b*.91,9.491),(.235,.235,.875),f.wood)
            p.bar((x+a*.905,y+b*.905,9.753),(x+a*.628,y+b*.628,12.582),.114,.114,f.dark)
            p.box((x+a*.896,y+b*.896,9.956),(.19,.19,.317),f.oxidized)
    for z,w,h,mat in [(9.69,2.393,.173,f.dark),(9.83,2.225,.144,f.green),(9.949,2.076,.11,f.zinc),
                        (10.693,1.706,.133,f.iron),(12.476,1.671,.167,f.green),(12.598,2.211,.091,f.cream)]:
        p.box((x,y,z),(w,w,h),mat)
    for a in (-1,1):
        for b in (-1,1):
            p.bar((x+a*.885,y+b*.86,9.984),(x-a*.787,y+b*.8,10.631),.056,.061,f.iron)
            p.bar((x+b*.851,y+a*.877,9.984),(x+b*.774,y-a*.791,10.631),.057,.062,f.iron,(1,0,0))
            p.bar((x+a*.727,y+b*.727,12.257),(x-a*.701,y+b*.706,11.86),.056,.06,f.green)
    p.roll((x,y,11.876),(1,0,0),[(-.886,.079),(.886,.079)],f.iron,20,True)
    p.turned((x,y,10.973),[(.479,0),(.489,.062),(.449,.098),(.372,.179),(.327,.263),
                          (.267,.542),(.233,.608),(.146,.667),(.07,.694),(.062,.879)],f.brass,60)
    p.oval((x,y,10.913),(.085,.085,.111),f.iron,12,16)
    for i in range(4):
        a=i*pi/2
        def point(u,v,z):
            return (x+u*cos(a)-v*sin(a),y+v*cos(a)+u*sin(a),z)
        p.panel([point(-1.136,-1.136,12.638),point(1.136,-1.136,12.638),point(.142,-.142,13.562),
                 point(-.142,-.142,13.562)],f.green)
        for k in samples(-1.109,1.109,9):
            p.bar(point(k,-1.136,12.649),point(k*.125,-.142,13.571),.033,.022,f.dark)
        p.bar(point(-1.133,-1.11,12.632),point(1.133,-1.11,12.632),.09,.087,f.iron)
        for u in samples(-1,1,8):
            p.oval(point(u,-1.121,12.554),(.028,.028,.035),f.light,5,8)
    p.box((x,y,13.553),(.286,.286,.154),f.dark)
    p.turned((x,y,13.597),[(.125,0),(.119,.098),(.163,.184),(.035,.301),(.017,.897)],f.brass,20)
    p.finish_asset(export)


def diner(export,f):
    p=Draw("Streamlined canopy and rain rim","diner.roof",1.638)
    # Rounded aluminium canopy, built up from a continuous curved cross section.
    # The two half-round ends face the outer corners of the diner.
    path=[(10.04+.804*cos(t),-.326+.804*sin(t))for t in samples(pi,1.5*pi,23)]
    path.extend([(17.97+.804*cos(t),-.326+.804*sin(t))for t in samples(1.5*pi,2*pi,23)])
    levels=[(0,2.698,f.dark),(.009,2.723,f.zinc),(.038,2.751,f.porcelain),(.041,2.793,f.red),(.036,2.811,f.cream),
            (.034,2.874,f.wine),(.037,3.033,f.wine),(.045,3.048,f.cream),(.042,3.058,f.red),(.039,3.08,f.brass),
            (.063,3.106,f.zinc),(.064,3.163,f.iron)]
    def edge(i,dist):
        a=path[max(0,i-1)]
        b=path[min(len(path)-1,i+1)]
        span=math.hypot(b[0]-a[0],b[1]-a[1])
        return (path[i][0]+dist*(b[1]-a[1])/span,path[i][1]-dist*(b[0]-a[0])/span)
    for i in range(len(path)-1):
        for (a,z,_),(b,h,m) in zip(levels,levels[1:]):
            p.panel([(*edge(i,a),z),(*edge(i+1,a),z),(*edge(i+1,b),h),(*edge(i,b),h)],m)
    p.panel([(*xy,2.699)for xy in reversed(path)],f.cream)
    p.panel([(*edge(i,.063),3.162)for i in range(len(path))],f.zinc)
    p.box((14.0,-.305,2.939),(9.536,.098,.45),f.dark)
    for i,x in enumerate(samples(10.064,17.95,26)):
        p.box((x,-.738,2.684),(.027,.736,.034),f.brass)
        if i%2==0:
            p.roll((x,-.901,2.682),(0,0,-1),[(0,.062),(.042,.061),(.052,.034)],f.dark,16,True)
            p.oval((x,-.902,2.622),(.042,.042,.032),f.light,7,12)
    p.label("H A N D   S P U N    S H A K E S",(11.654,-1.182,2.921),2.263,f.letters,stretch=.78)
    p.label("B R E A K F A S T    A L L    D A Y",(16.394,-1.182,2.921),2.351,f.letters,stretch=.76)
    for x in (9.02,18.988):
        for i in range(6):
            p.box((x,-.323,.449+.074*i),(.739,.08,.023),f.zinc)
    p.finish_asset(export)

    p=Draw("Redbird bakery clock and roof plant","diner.clock",.96)
    x=14.031
    for s in (-1,1):
        p.bar((x+s*.374,-.219,3.527),(x+s*.374,-1.121,3.081),.054,.065,f.iron)
        p.bar((x+s*.375,-.185,2.703),(x+s*.375,-1.128,2.958),.052,.067,f.iron)
    center=(x,-1.188,3.053)
    p.roll(center,(0,-1,0),[(-.082,.478),(.005,.511),(.044,.498),(.066,.477),(.072,.431)],f.wine,72,True)
    p.roll(center,(0,-1,0),[(.072,.451),(.078,.454),(.095,.418)],f.brass,72,True)
    p.roll(center,(0,-1,0),[(.095,.403),(.106,.399)],f.letters,72,True)
    for i in range(60):
        t=i*tau/60
        r=.291 if i%5==0 else .356
        p.bar((x+sin(t)*r,-1.304,3.053+cos(t)*r),(x+sin(t)*.378,-1.304,3.053+cos(t)*.378),
              .021 if i%5==0 else .009,.012,f.dark)
    for t,length,h in ((1.029,.268,.019),(-.796,.339,.015)):
        p.bar((x-sin(t)*.061,-1.325,3.053-cos(t)*.061),(x+sin(t)*length,-1.325,3.053+cos(t)*length),h,.013,f.iron)
    p.bolt((x,-1.34,3.053),f.brass,.021)
    # Double-shell roof sign with a steel return, ribbed wings and standoff script.
    # The lower two chrome wings clear the clock bezel.
    center=(14.031,-.856,4.137)
    x,y,z=center
    for u in (-1.25,1.25):
        p.box((x+u,-.589,z-.414),(.117,.134,1.37),f.dark)
        p.bar((x+u,-.602,z+.042),(x+u,.756,3.59),.082,.08,f.iron)
    for sign in (-1,1):
        for i in range(3):
            a=(x+sign*1.41,-.832,4.217-i*.172)
            b=(x+sign*(3.82-i*.382),-.83,4.514-i*.26)
            p.bar(a,b,.143,.098,f.zinc)
            p.bar((a[0],-.893,a[2]),(b[0],-.891,b[2]),.084,.032,f.red if i==0 else f.aqua)
    for radius,dy,thickness,mat in [(1.08,0,.183,f.dark),(1.045,-.023,.151,f.zinc),
                                      (1.013,-.046,.12,f.porcelain),(.961,-.072,.086,f.wine)]:
        outline=[(x+radius*1.974*cos(t),z+radius*.61*sin(t))for t in arc(74)[:-1]]
        p.emboss(outline,y+dy,thickness,mat)
    for rad,r,mat in ((1.077,.015,f.zinc),(.997,.017,f.brass),(.932,.008,f.letters)):
        p.tube([(x+rad*1.974*cos(t),y-.083,z+rad*.61*sin(t)) for t in arc(82)],r,mat,8)
    for i in range(34):
        a=i*tau/34
        p.oval((x+1.994*cos(a),y-.092,z+.616*sin(a)),(.021,.024,.019),f.light,6,8)
    for dz,dy,m in [(-.047,-.092,f.dark),(0,-.114,f.letters)]:
        p.letters("Redbird",2.945,lambda u,v:(x+u,y+dy,z+v*.88+u*.061+dz),m,True)
    # Intake, ducts, rain caps, condensing fins and conduit, visible from the hill.
    for j,(x,y,z) in enumerate(((10.78,2.1,3.874),(15.67,4.996,3.94),(17.7,1.425,3.853))):
        p.box((x,y,z),(.967,1.462,.673),f.zinc)
        for h in (z-.304,z+.339):
            p.box((x,y,h),(1.004,1.49,.076),f.iron)
        for i in range(13):
            p.box((x,y-.756,z-.202+.034*i),(.766,.049,.018),f.dark)
        p.tube([(x+.26,y,z+.32),(x+.26,y,z+.834),(x+.26,y+.053,z+.963),
                (x+.26,y+.174,z+1.002),(x+.26,y+1.16,z+1.002)],.129,f.zinc,18)
        p.roll((x-.216,y-.13,z+.163),(0,0,1),[(0,.158),(.705,.155),(.715,.176),(.778,.174),
                                               (.799,.11),(1.016,.11),(1.019,.248),(1.096,.166)],f.iron,24,True)
    p.finish_asset(export)


def build(export,f):
    market(export,f)
    bread(export,f)
    hotel(export,f)
    diner(export,f)

