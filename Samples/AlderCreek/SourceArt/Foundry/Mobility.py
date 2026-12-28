"""Alder Creek Electric no. 7. A narrow-gauge, double-ended streetcar with timber framing."""
from Fabrication import Draw
from Fabrication import cos,sin,pi,tau,samples,arc,random
from RoadProfile import road_z

from Track import CENTRE, GAUGE, RADIUS, AXLE, TOP, POLES, SPAN, support


def railway(col,f):
    rng=random.Random(2016)
    p=Draw("Foundry Avenue embedded rail","rail.road",1.816)
    # Both rails share a measured top plane. Heads flare above the dark flangeway.
    for s in (-1,1):
        y=CENTRE+s*GAUGE*.5
        for i in range(10):
            x=-21.89+i*5.968
            p.box((x,y,TOP-.0077),(5.961,.154,.0098),f.black)
            p.box((x,y,TOP-.0019),(5.959,.052,.0038),f.zinc)
            p.box((x,y+s*.042,TOP-.002),(5.953,.011,.005),f.oxidized)
            p.box((x,y-s*.064,TOP-.003),(5.957,.009,.003),f.iron)
            for dx in (-2.79,2.79):
                p.bolt((x+dx,y+s*.062,TOP-.007),f.iron,.013,(0,0,1))
        for k in range(67):
            x=rng.uniform(-24,34)
            l=rng.uniform(.154,.789)
            p.panel([(x-l,y+s*.092,TOP-.0039),(x,y+s*.067,TOP-.0039),
                     (x+l,y+s*.116,TOP-.0039),(x,y+s*(.099+rng.random()*.044),TOP-.0039)][::s],f.oxidized)
        # Extend the western guideway along the straight approach, before
        # the road starts to curve. There is room to walk past the terminus.
        for off,w,z,d,m in ((0,.154,-.0077,.0098,f.black),(0,.052,-.0019,.0038,f.zinc),
                             (.042,.011,-.002,.005,f.oxidized),(-.064,.009,-.003,.003,f.iron)):
            p.box((-26.249,y+s*off,TOP+z),(2.74,w,d),m)
    for x in (-27.587,34.786):
        p.box((x,CENTRE,-.118),(.16,1.497,.031),f.iron)
        for j in range(7):
            p.bolt((x,CENTRE-.68+.215*j,-.1015),f.zinc,.019,(0,0,1))
    p.finish_asset(col)

    p=Draw("Street railway span wires, line cutouts and insulators","rail.span",2.31)
    # Anchor each cross-span at a different service bay. The contact wire runs
    # straight over the guideway while the messengers sag between towers.
    poles=POLES
    for k,x in enumerate(poles):
        if k==SPAN:
            # The marked crossing and its lowered apron stay free of columns.
            for yy,sign in ((-12.51,1),(.042,-1)):
                p.box((x,yy,5.429),(.19,.257,.403),f.dark)
                for off in (-.126,.126):
                    p.tube([(x+off,yy,5.496),(x+off*.4,(CENTRE+yy)*.5,5.112),
                            (x+off*.12,CENTRE,4.928)],.012,f.iron,9)
            p.turned((x,CENTRE,4.535),[(.025,0),(.036,.176),(.081,.218),(.061,.287),(.046,.411)],f.porcelain,12)
            continue
        s=1 if k%2==0 else -1
        y=support(k)
        p.turned((x,y,.017),[(.136,0),(.142,.127),(.109,.196),(.093,.837),
                              (.083,.947),(.071,4.86),(.056,5.053),(.05,5.721),(.022,5.885)],f.iron,14)
        for z in (.719,1.004,4.877,5.761):
            p.turned((x,y,z),[(.08,0),(.103,.036),(.089,.074)],f.brass,12)
        for tip in (-1,1):
            p.tube([(x,y,4.882),(x,CENTRE+tip*.48,4.882)],.032,f.iron,9)
            p.tube([(x,y,5.681),(x,CENTRE+tip*.48,4.901)],.013,f.iron,8)
        p.turned((x,CENTRE,4.547),[(.026,0),(.031,.162),(.083,.174),(.068,.205),
                                   (.073,.229),(.063,.274),(.04,.319)],f.porcelain,12)
        if k in (0,2,5,6):
            p.box((x,y-.122*s,2.279),(.41,.064,.682),f.dark)
            p.box((x,y-.166*s,2.308),(.373,.019,.599),f.cream)
            p.label("STOP",(x,y-.184*s,2.164),.332,f.wine,(0,-s))
            p.label("7",(x,y-.185*s,2.408),.113,f.dark,(0,-s))
    for x,next_x in zip(poles,poles[1:]):
        p.tube([(x,CENTRE,4.567),(next_x,CENTRE,4.567)],.011,f.oxidized,8)
        p.tube([(x+(next_x-x)*t,CENTRE,4.926-.783*t*(1.-t))for t in samples(0,1,16)],.008,f.dark,6)
        for t in (.25,.5,.75):
            p.tube([(x+(next_x-x)*t,CENTRE,4.562),(x+(next_x-x)*t,CENTRE,4.926-.783*t*(1.-t))],
                   .005,f.dark,5)
    p.finish_asset(col)


def wheel(col,f):
    # The axle assembly is duplicated by the scene with independent component IDs.
    p=Draw("Flanged axle and journal","car.bogie",.75)
    p.roll((0,0,0),(0,1,0),[(-.746,.071),(.746,.071)],f.iron,20,True)
    for s in (-1,1):
        axis=(0,s,0)
        center=(0,s*.561,0)
        p.roll(center,axis,[(-.069,.293),(-.06,.32),(-.045,.319),(-.035,RADIUS),(.062,RADIUS),
                            (.079,.309),(.084,.292)],f.iron,52,True)
        p.roll(center,axis,[(.084,.268),(.09,.249),(.099,.121),(.142,.107),(.151,.087)],f.oxidized,50,True)
        p.roll(center,axis,[(.151,.065),(.161,.061),(.171,.028)],f.zinc,24,True)
        for a in arc(9)[:-1]:
            p.roll((.191*cos(a),s*.662,.191*sin(a)),axis,[(0,.044),(.003,.043)],f.dark,12,True)
            p.bolt((.127*cos(a),s*.669,.127*sin(a)),f.zinc,.009,axis)
    p.finish_asset(col)


def running_gear(p,f):
    steel=f.iron
    p.box((0,0,.552),(5.576,1.433,.247),steel)
    p.box((0,0,.714),(5.984,1.778,.111),f.wood)
    p.box((0,0,.786),(6.042,1.756,.055),f.dark)
    for side in (-1,1):
        for z,d,h in ((.517,.747,.081),(.653,.782,.072),(.761,.864,.063)):
            p.box((0,side*d,z),(4.987,.081,h),steel)
        for i in range(12):
            x=-2.415+i*.437
            p.box((x,side*.78,.611),(.039,.058,.17),f.oxidized)
            p.bolt((x,side*.828,.66),f.zinc,.013,(0,side,0))
        for sign in (-1,1):
            x=sign*AXLE
            for i in range(5):
                p.box((x,side*.793,.374+i*.021),(.813-.08*i,.066,.019),f.iron)
            p.box((x,side*.788,.339),(.188,.082,.163),f.iron)
            p.roll((x,side*.815,.322),(0,side,0),[(0,.091),(.041,.091),(.055,.069)],f.zinc,18,True)
            for offset in (-.382,.382):
                p.tube([(x+offset+.051*cos(t),side*.769+.052*sin(t),.341+t*.006)
                        for t in samples(0,10*pi,65)],.009,f.zinc,6)
                p.bar((x+offset,side*.781,.482),(x+offset*1.67,side*.779,.659),.07,.063,steel)
            for j,h in enumerate((.292,.477,.653)):
                p.box((sign*2.641,side*(.896-.059*j),h),(.693,.221,.058),f.iron)
                p.box((sign*2.641,side*(1.004-.059*j),h),(.653,.014,.028),f.brass)
    p.roll((-.721,0,.299),(0,1,0),[(-.541,.142),(-.508,.18),(.508,.18),(.541,.142)],f.dark,18,True)
    p.box((.424,0,.308),(.867,1.074,.278),steel)
    for y in (-.257,-.217,.144):
        p.tube([(-1.357,y,.249),(-.941,y,.224),(.539,y,.221),(1.497,y,.301)],.021,f.oxidized,9)


def car(col,f):
    p=Draw("Sparrow no 7 body and interior","car.saloon",1.16)
    cream=f.scanned('Tin butter','paint',(.905,.688,.389))
    enamel=f.scanned('Sparrow valley','paint',(.033,.134,.119))
    saffron=f.scanned('Denver red','paint',(.663,.13,.043))
    seat=f.scanned('Cordovan','leather',(.62,.331,.156))
    pane=f.pigment('Rolled cab glass',(.134,.205,.178),.127,both=True)
    pane['antThinGlass']=True
    pane.node_tree.nodes.get("Principled BSDF").inputs['Alpha'].default_value=.167
    pane.diffuse_color=(.134,.205,.178,.167)
    running_gear(p,f)
    for sign in (-1,1):
        y=.867*sign
        for z,h,m in ((.825,.049,f.iron),(1.112,.524,enamel),(1.39,.053,f.brass),
                      (1.447,.061,cream),(1.488,.027,f.wood),(2.41,.132,cream),
                      (2.524,.097,saffron),(2.589,.045,f.dark)):
            p.box((0,y,z),(4.433,.083,h),m)
        p.box((0,y,1.912),(4.414,.017,.862),pane)
        for j,x in enumerate(samples(-2.176,2.176,8)):
            p.box((x,y,1.914),(.074,.099,.911),cream)
            p.box((x,y+.047*sign,1.913),(.036,.014,.858),f.wood)
            if j<8:
                p.box((x+.272,y,2.149),(.481,.062,.027),f.wood)
                p.box((x+.272,y,2.334),(.461,.073,.039),f.brass)
                for dx in (-.136,.136):
                    p.bolt((x+.272+dx,y+.044*sign,.897),f.brass,.009,(0,sign,0))
        for z in (.991,1.327):
            p.box((0,.913*sign,z),(4.368,.012,.017),f.porcelain)
        p.label("A L D E R    C R E E K    E L E C T R I C",(0,.923*sign,1.157),3.813,f.letters,(0,sign),stretch=1.147)
        for end in (-1,1):
            # Two inset folding doors, separate glass, kick plate, brass hinges and grab irons.
            for x in (2.423,2.787):
                x*=end
                p.box((x,.786*sign,1.105),(.364,.071,.605),enamel)
                p.box((x,.787*sign,1.943),(.284,.031,1.001),pane)
                p.box((x,.787*sign,2.459),(.364,.071,.187),cream)
                p.box((x,.837*sign,.937),(.298,.024,.149),f.zinc)
                for dx in (-.158,.158):
                    p.box((x+dx,.79*sign,1.91),(.047,.069,1.048),f.wood)
                for z in (1.05,1.435,2.416):
                    p.box((x+.155,.83*sign,z),(.053,.031,.089),f.brass)
            for x in (2.212,2.952):
                p.tube([(end*x,sign*.822,.818),(end*x,sign*.949,.854),
                        (end*x,sign*.949,1.86),(end*x,sign*.821,1.94)],.017,f.brass,10)
            p.box((end*2.607,sign*.787,2.589),(.816,.087,.085),enamel)
        # Bench, slatted backs, suspended light pulls and vertical grab bars.
        for x in samples(-1.927,1.927,6):
            p.box((x,.569*sign,1.04),(.612,.356,.429),f.wood)
            p.oval((x,.558*sign,1.235),(.34,.257,.122),seat,8,16)
            p.oval((x,.767*sign,1.374),(.344,.064,.226),seat,8,16)
            p.tube([(x,.427*sign,2.543),(x,.427*sign,2.337)],.013,f.brass,7)
            p.tube([(x+.074*cos(t),.428*sign,2.254+.088*sin(t))for t in arc(14)],.009,f.wood,7)
        for x in (-2.1,0,2.1):
            p.tube([(x,.424*sign,.806),(x,.424*sign,2.563)],.019,f.brass,10)

    for d in (-1,1):
        # Inset transom with repeatable route board, headlamp and fold-up safety fender.
        for i in range(3):
            t0,t1=(-1+i*2/3,-1+(i+1)*2/3)
            for z0,z1,m in ((.739,1.443,enamel),(1.445,2.331,pane),(2.344,2.589,cream)):
                r=lambda t,z:(d*(3.17-.175*t*t),d*t*.807,z)
                p.panel([r(t0,z0),r(t1,z0),r(t1,z1),r(t0,z1)],m)
        for t in (-1,-.333,.333,1):
            p.box((d*(3.17-.175*t*t),d*t*.807,1.643),(.096,.058,1.834),cream if abs(t)==1 else f.wood)
        for z,h,m in ((.706,.149,f.iron),(.806,.053,f.brass),(1.458,.054,cream),(2.355,.058,f.wood)):
            p.tube([(d*(3.192-.191*t*t),t*.844,z)for t in samples(-1,1,18)],h*.49,m,9)
        for sy in (-1,1):
            p.roll((d*3.139,sy*.463,1.152),(d,0,0),[(0,.072),(.051,.067),(.064,.051)],saffron,18,True)
            p.label("7",(d*3.194,sy*.425,.987),.116,f.letters,(d,0))
        p.roll((d*3.149,0,1.122),(d,0,0),[(0,.143),(.079,.158),(.103,.149),(.114,.127)],f.brass,36,True)
        p.oval((d*3.271,0,1.122),(.047,.124,.124),f.light,12,20)
        p.box((d*3.178,0,2.481),(.082,1.192,.219),f.dark)
        p.label('FOUNDRY   LINE',(d*3.227,0,2.479),.973,f.letters,(d,0))
        for y in samples(-.793,.793,14):
            p.bar((d*3.096,y,.699),(d*3.335,y,.263),.027,.029,f.iron)
        p.tube([(d*3.335,-.815,.263),(d*3.335,.815,.263)],.037,f.iron,10)
        p.box((d*2.916,0,1.393),(.314,1.402,.115),f.wood)
        p.roll((d*2.859,.29*d,1.529),(0,0,1),[(0,.117),(.193,.109)],f.iron,19,True)
    # Continuous arched sheet roof and standing seams.
    p.sheet(samples(-3.21,3.21,4),samples(-1.,1.,26),lambda x,t:(x,.977*t,2.836-.211*t*t),(0,0,1),f.iron,(4,1))
    p.box((0,0,2.593),(6.351,1.906,.058),f.wood)
    for x in samples(-3.21,3.21,13):
        p.tube([(x,.973*t,2.841-.211*t*t)for t in samples(-1,1,17)],.013,f.zinc,7)
        if abs(x)>3.19:
            p.panel([(x,.972*t,2.833-.211*t*t)for t in samples(-1,1,21)][::(-1 if x>0 else 1)],f.iron)
    for dx in (-1,1):
        p.box((0,dx*.952,2.607),(6.515,.096,.071),f.dark)
    for x in (-1.757,-.547,.547,1.757):
        p.turned((x,0,2.832),[(.173,0),(.172,.064),(.201,.094),(.235,.096),(.101,.171)],f.zinc,18)
        p.oval((x,0,2.503),(.107,.114,.061),f.light,6,16)
    # Centre bow collector. Its sprung shoe stays on the level contact wire.
    for y in (-.316,.316):
        p.box((0,y,2.908),(1.281,.073,.13),f.dark)
        for sign in (-1,1):
            a=(0,y,2.957)
            b=(sign*.844,y,3.798)
            c=(0,y,4.567-TOP-.036)
            p.bar(a,b,.054,.041,f.iron)
            p.bar(b,c,.042,.036,f.zinc)
            p.bolt(b,f.brass,.039,(0,1 if y>0 else -1,0))
    p.tube([(0,-.616,4.567-TOP-.109),(0,-.54,4.567-TOP-.033),(0,.54,4.567-TOP-.033),
            (0,.616,4.567-TOP-.109)],.029,f.iron,9)
    p.finish_asset(col)
    wheel(col,f)


def build(export, finishes):
    railway(export,finishes)
    car(export,finishes)

