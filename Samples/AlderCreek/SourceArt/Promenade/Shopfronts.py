"""Four south-facing businesses. Geometry stays behind the original glazing or on the lintels."""
from math import sin,cos,pi,tau
from random import Random
import bpy
from Buildings import prune
from StreetNeighbours import SHOPS, FRONT

def wrap_label(p,k,j,t,x,y,z,r,h):
    # Cylindrical print with a gap behind the bottle.
    u0=(512*j+6)/2048
    u1=(512*j+506)/2048
    v1=1-(960+252*t+5)/2048
    v0=v1-242/2048
    for b in range(14):
        u=b/14
        v=(b+1)/14
        def side(q,h0):
            angle=(q-.5)*2.62
            return (x-r*sin(angle),y+r*cos(angle),z+h0)
        l=u0+(u1-u0)*u
        a=u0+(u1-u0)*v
        p.panel([side(u,0),side(v,0),side(v,h),side(u,h)],k.ink,[(l,v0),(a,v0),(a,v1),(l,v1)])

def bottle(p,k,x,y,z,r,h,t,m):
    p.turned((x,y,z),[(.74*r,0),(.91*r,.002),(r,.009),(r,h*.602),
        (r*.969,h*.693),(r*.82,h*.78),(r*.443,h*.839),(.421*r,h*.856),
        (.421*r,h*.944),(.52*r,h*.952),(.52*r,h*.98)],m,24)
    p.turned((x,y,z+h*.962),[(r*.534,0),(r*.58,.004),(r*.58,.017),(r*.524,.022)],k.brass if t else k.ivory,20)
    wrap_label(p,k,1,t,x,y,z+h*.149,r+.0011,h*.42)

def tin(p,k,x,y,z,r,h,t):
    p.turned((x,y,z),[(r-.005,0),(r,.006),(r,h-.005),(r-.004,h)],(k.inkblue,k.red,k.green)[t],28)
    for dz in (.003,h-.007):
        p.turned((x,y,z+dz),[(r,0),(r+.003,.002),(r+.003,.009),(r,.011)],k.steel,28)
    p.turned((x,y,z+h),[(r-.012,0),(r-.012,.005),(r-.018,.008)],k.steel,24)
    wrap_label(p,k,0,t,x,y,z+.024,r+.001,h-.046)
    for side in (-1,1):
        p.roll((x+side*r,y,z+h*.73),(side,0,0),[(0,.016),(.007,.016),(.012,.012)],k.steel,12,True)
    p.sweep([(x+(r+.012)*cos(t*pi/14),y+.37*r*sin(t*pi/14),z+h*.73-.84*r*sin(t*pi/14))for t in range(15)],.0024,k.steel,6)

def creams(p,k,c,w,side,rng):
    tones=[k.paint('amber glass',(.192,.048,.006),.191,.143),
           k.paint('jade glass',(.009,.117,.091),.183,.16),k.ivory]
    for row in range(3):
        z=.784+row*.43
        n=6 if row!=1 else 5
        for i in range(n):
            x=c+(i-(n-1)*.5)*w/n
            # Assorted boxed powders and paired glass vials.
            t=(i+row+side)%3
            for j in range(2 if (row+i)%3 else 1):
                radius=.048 if j else .062
                xx=x+(j-.31)*.134
                y=-13.168+rng.uniform(-.037,.01)
                h=.204+rng.uniform(-.018,.064)-.034*j
                bottle(p,k,xx,y,z,radius,h,t,tones[(t+j)%3])
            if (i+row)%3==0:
                p.box((x+.093,-13.204,z+.13),(.115,.146,.26),k.ivory)
                k.sign(p,(512,960+252*t,512,252),x+.093,-13.129,z+.146,.103,.079,1)
                p.box((x+.093,-13.125,z+.203),(.117,.006,.009),k.red)
    # Apothecary scale, two suspended pans and centre pointer.
    x=c+.236*side
    p.turned((x,-12.909,.52),[(.124,0),(.143,.012),(.149,.036),(.128,.052),(.068,.081)],k.green,36)
    p.turned((x,-12.909,.592),[(.046,0),(.026,.057),(.017,.463),(.036,.512),(.011,.551)],k.brass,20)
    p.sweep([(x-.249,-12.909,1.067),(x,-12.909,1.103),(x+.249,-12.909,1.067)],.009,k.brass,12)
    for dx in (-.249,.249):
        for a in range(3):
            p.sweep([(x+dx,-12.909,1.064),(x+dx+.112*cos(tau*a/3),-12.909+.112*sin(tau*a/3),.814)],.00165,k.brass,6)
        p.turned((x+dx,-12.909,.773),[(.041,0),(.089,.014),(.115,.04),(.109,.045)],k.brass,32)

def tools(p,k,c,w,side,rng):
    for j in range(3):
        n=5+j%2
        for i in range(n):
            x=c+(i-(n-1)*.5)*w/n
            tin(p,k,x,-13.197,.784+j*.43,.098 if i%2 else .113,rng.uniform(.166,.233),(j+i)%3)
        # Price slips on the front edge of the shelf.
        for i in (-1,1):
            x=c+i*w*.32
            p.box((x,-13.027,.74+j*.43),(.207,.009,.077),k.paper)
            k.sign(p,(0,960+252*j,512,252),x,-13.021,.741+j*.43,.2,.071,1)
    for i in range(7):
        x=c+w*(i-3)/8.
        p.roll((x,-12.934,.594),(0,0,1),[(0,.038),(.247,.026),(.29,.014)],k.wood,12,True)
        p.box((x,-12.934,.88),(.135,.043,.064),k.steel)
        p.box((x,-12.934,.958),(.128,.034,.101),k.ivory)
        for j in range(11):
            p.box((x+(j-5)*.011,-12.916,.96),(.003,.005,.095),k.wood)

def safe(p,k,c,w,side,rng):
    # Clockwork and a riveted, recessed strongbox door in each bank display.
    x=c+.513*side
    p.box((x,-13.18,1.345),(.742,.343,.806),k.dark)
    p.box((x,-12.991,1.344),(.688,.047,.762),k.green)
    k.trim(p,x,-12.96,1.344,.634,.706,.033,k.brass,.009)
    for i in (-1,1):
        p.turned((x+.325,-12.954,1.344+.204*i-.052),[(.024,0),(.024,.101),(.018,.107)],k.steel,14)
        for j in (-1,1):k.button(p,x+i*.275,-12.957,1.344+j*.313,.012,1)
    for r,m,y in ((.19,k.brass,-12.942),(.169,k.inkblue,-12.921),(.092,k.steel,-12.893)):
        p.roll((x,y,1.373),(0,1,0),[(-.024,r*.98),(-.014,r),(.004,r),(.009,r*.93)],m,40,True)
    for j in range(28):
        a=tau*j/28.
        p.sweep([(x+.14*cos(a),-12.91,1.373+.14*sin(a)),(x+.16*cos(a),-12.91,1.373+.16*sin(a))],.004,k.ivory,6)
    for j in range(3):
        a=tau*j/3.+.261
        p.sweep([(x,-12.861,1.373),(x+.152*cos(a),-12.858,1.373+.152*sin(a))],.012,k.brass,10)
    p.roll((x,-12.906,1.373),(0,1,0),[(0,.032),(.067,.036),(.077,.024)],k.brass,20,True)
    for i in range(4):
        x=c+(i*.09+.084)*(-side)
        p.box((x,-13.107,1.096),(.082,.216,.307),[k.inkblue,k.red,k.dark,k.green][i])
        for z in (.98,1.004,1.211):p.box((x,-12.996,z),(.079,.007,.008),k.brass)

def lounge(p,k,c,side):
    # The window chair has a rolled back, a separate seat, short splayed legs and wooden arms.
    cx=c+.674*side
    y=-13.109
    fabric=bpy.data.materials['Elm House aged exterior finish']
    enamel=bpy.data.materials['Elm House window paint']
    for s in (-1,1):
        for t in (-1,1):
            a=cx+.171*s
            b=y+.165*t
            p.sweep([(a+.027*s,b+.034*t,.516),(a,b,.734)],.022,k.wood,12)
            p.turned((a+.026*s,b+.034*t,.515),[(.025,0),(.025,.018),(.021,.027)],k.brass,12)
        p.sweep([(cx+.222*s,y+.172,.69),(cx+.222*s,y+.143,.918),(cx+.222*s,y-.176,.968)],.018,k.brass,14)
        k.sill(p,cx+.222*s,y,.945,.062,.41,.036,k.wood)
    k.sill(p,cx,y,.694,.486,.448,.067,k.wood)
    p.press([(.711,cx,y,.198,.198,.047),(.721,cx,y,.217,.207,.048),
             (.768,cx,y,.226,.213,.059),(.819,cx,y,.211,.196,.047),
             (.836,cx,y,.197,.166,.062)],fabric,steps=7)
    p.press([(.694,cx,y-.171,.209,.042,.031),(.814,cx,y-.203,.235,.054,.041),
             (1.094,cx,y-.244,.239,.063,.042),(1.161,cx,y-.249,.204,.059,.051),
             (1.184,cx,y-.253,.136,.03,.021)],fabric,steps=8)
    for a in (-.115,0,.115):
        k.button(p,cx+a,y-.16,1.011,.013,1)
    # Brass keys and envelopes in a pigeonhole rack, fixed to the rear lining.
    u=c-.542*side
    p.box((u,-13.538,1.456),(.907,.123,.679),k.wood)
    p.box((u,-13.462,1.456),(.853,.039,.626),k.dark)
    for i in range(5):
        p.box((u-.421+.2105*i,-13.421,1.456),(.018,.123,.639),enamel)
        p.box((u,-13.427,1.147+.154*i),(.86,.132,.017),enamel)
    for i in range(4):
        for j in range(4):
            a=u-.316+i*.2105
            b=1.182+j*.154
            p.box((a,-13.353,b),(.134,.015,.035),k.brass)
            if (i+2*j)%3:
                p.box((a,-13.398,b+.042),(.164,.008,.085),k.paper)
                for s in (-1,1):p.sweep([(a+s*.079,-13.39,b+.083),(a,-13.39,b+.042)],.002,k.wood,5)


def guest(p,k,c,w,side,rng):
    lounge(p,k,c,side)
    p.turned((c,-13.056,.894),[(.121,0),(.124,.023),(.069,.053),(.029,.153),(.039,.167)],k.brass,28)
    # Travel cases and pleated reading light for the boarding house.
    for j in range(2):
        x=c-.72*side
        z=.529+.188*j
        k.sill(p,x,-12.999,z+.088,.579-.048*j,.411,.175,k.red if j else k.wood)
        for s in (-1,1):
            p.box((x+s*.193,-12.789,z+.085),(.048,.023,.186),k.dark)
            p.box((x+s*.193,-12.772,z+.084),(.062,.015,.048),k.brass)
        p.sweep([(x-.064,-12.804,z+.084),(x-.048,-12.755,z+.084),(x+.048,-12.755,z+.084),(x+.064,-12.804,z+.084)],.009,k.brass,8)
    p.turned((c,-13.056,1.048),[(.028,0),(.029,.161),(.065,.179)],k.brass,22)
    p.turned((c,-13.056,1.202),[(.211,0),(.21,.02),(.14,.259),(.131,.26)],k.lit,32)
    for j in range(18):
        a=j*tau/18
        p.sweep([(c+.211*cos(a),-13.056+.211*sin(a),1.215),(c+.141*cos(a),-13.056+.141*sin(a),1.458)],.003,k.brass,6)

def build(k):
    k.printed('south')
    rng=Random(874)
    for j,shop in enumerate(SHOPS):
        tag='district.south.'+shop.key
        x=shop.x
        left=x-shop.width*.5
        w=shop.width*.5-1.42
        p=k.panel(tag)
        if j==3:
            # The old box seats floated above the plinth and clipped the luggage.
            prune(k.objects[tag+'.display'],lambda mat,a,b:
                  a.y> -13.46 and b.y< -12.815 and a.z>.60 and b.z<1.22 and b.x-a.x<.54 and
                  abs((a.x+b.x)/2-x)>1.05 and 'lining' not in mat and b.x-a.x>.051)
        if j<=2:
            # Retain the old shelf boards, trim and upper/back-room baffles.
            prune(k.objects[tag+'.display'], lambda mat,a,b:
                a.y> -13.405 and b.y< -12.783 and a.z>.599 and b.z<2.249 and b.x-a.x<.632 and
                (b.z-a.z<.312) and 'shadowed display' not in mat)
        for sign in (-1,1):
            c=x+sign*(shop.width*.25+.18)
            # Lit valance over the real inset. Keep the diffuser below the window head.
            p.box((c,-12.885,2.188),(w-.126,.231,.065),k.green)
            p.box((c,-12.887,2.152),(w-.204,.15,.018),k.lit)
            p.sweep([(c-w*.46,-12.756,2.148),(c+w*.46,-12.756,2.148)],.009,k.brass,8)
            for edge in (-1,1):
                p.box((c+edge*(w*.5-.127),-12.856,1.34),(.048,.073,1.591),k.brass)
                p.box((c+edge*(w*.5-.127),-12.846,.587),(.137,.103,.102),k.green)
            if j<=1:
                for r in range(3):
                    p.box((c,-13.04,.76+.43*r),(w-.39,.026,.034),k.brass)
                    p.box((c,-13.072,.729+.43*r),(w-.47,.05,.012),k.lit)
            (tools,creams,safe,guest)[j](p,k,c,w-.43,sign,rng)
            # A suspended trade card in one bay and boxed window illustration in the other.
            if sign==-1:
                a=c+(.221 if j==2 else -.221)*w
                for dx in (-.246,.246):
                    p.sweep([(a+dx,-12.769,2.186),(a+dx,-12.769,1.751)],.004,k.brass,7)
                p.box((a,-12.774,1.599),(.672,.027,.312),k.dark)
                k.sign(p,(512*j,736,512,224),a,-12.759,1.599,.64,.282,1)
            else:
                a=c+(-.243 if j==2 else .243)*w
                p.box((a,-12.798,1.349),(.636,.033,.916),k.dark)
                k.sign(p,(512*j,0,512,736),a,-12.778,1.349,.603,.883,1)
                k.trim(p,a,-12.771,1.349,.609,.892,.019,k.brass,.008)
                for dx in (-.224,.224):
                    p.sweep([(a+dx,-12.78,2.186),(a+dx,-12.78,1.795)],.004,k.brass,7)
        # Layer the upper sash behind the existing glass. Vary the opening and
        # the height of the pulled shade independently in each upstairs room.
        levels=(-.22,.22) if j==0 else (-.31,0.,.31)
        for n,offset in enumerate(levels):
            q=x+shop.width*offset
            bottom=3.49 if j==0 else 3.84
            top=min(shop.height-1.,bottom+(1.25 if j==0 else 1.72))
            width=(1.37 if j==3 else 1.04)-.16
            illuminated=(n+2*j)%3==1
            lamp=k.paint('amber linen',(.61,.373,.181),.81,0,(.531,.232,.082)) if illuminated else k.wood
            p.box((q,-12.823, (top+bottom)/2),(width,.014,top-bottom-.14),lamp)
            pleat=k.paint('ivory voile',(.689,.588,.423),.893)
            height=top-.121-rng.uniform(.12,.51)
            for edge in (-1,1):
                gather=rng.uniform(.143,.348)
                def hem(a,v):
                    return (q+edge*width*(.474-a*gather*(.836+.164*v)),
                            -12.745+.016*sin(7*pi*a+.3*v),bottom+.082+(top-bottom-.16)*v+.011*sin(7*pi*a)*(1-v))
                for lane in range(22):
                    u=lane/22
                    v=(lane+1)/22
                    corners=[hem(u,0.),hem(v,0.),hem(v,1.),hem(u,1.)]
                    p.panel(corners if edge>0 else corners[::-1],pleat)
            p.box((q,-12.697,(height+top-.077)*.5),(width,.012,top-.077-height),k.ivory)
            p.sweep([(q-width*.5,-12.683,height),(q+width*.5,-12.683,height)],.009,k.brass,7)
        # The old flat facade had no lock or pull on the street side.
        p.box((x,-12.642,1.732),(.417,.027,.294),k.brass)
        k.sign(p,(512*j,1716,512,332),x,-12.626,1.732,.397,.27,1)
        for dx in (-.162,.162):
            p.sweep([(x+dx,-12.646,1.872),(x,-12.646,2.085)],.004,k.dark,7)
        for dz in (.78,1.256):
            p.roll((x+.381,-12.71,dz),(0,1,0),[(0,.045),(.085,.046),(.094,.031)],k.brass,20,True)
        p.sweep([(x+.381,-12.617,.78),(x+.381,-12.556,.79),(x+.381,-12.556,1.239),(x+.381,-12.617,1.256)],.019,k.brass,12)
        k.finish(tag+'.display',p)
        p=k.panel('Sign lights')
        # Recess the street number into a backed brass plate below the business name.
        depth=2.76 if j==2 else 2.61
        p.box((x,-12.352,depth),(2.31,.084,.18),k.inkblue)
        k.trim(p,x,-12.304,depth,2.264,.156,.021,k.brass,.005)
        number=k.objects[tag+'.sign.number']
        number.location.z=2.436
        number.location.y=-12.291
        p.box((x,-12.351,2.436),(.292,.092,.131),k.dark)
        k.trim(p,x,-12.302,2.436,.272,.119,.016,k.brass,.004)
        if j!=2:
            # Retain the existing canvas and land each stay on a wall-mounted hinge.
            width=(6.80,8.253,0.,7.56)[j]
            for side in (-1,1):
                c=x+side*.266*width
                for i in (-1,0,1):
                    a=c+i*width*.217
                    # A vertical tie suspends the lower hinge at the central pane.
                    k.sill(p,a,-12.378,2.69,.08,.238,.097,k.dark)
                    p.sweep([(a,-12.303,2.689),(a,-12.303,2.001)],.013,k.dark,10)
                    for z in (2.007,2.702):
                        p.roll((a,-12.329,z),(0,1,0),[(0,.043),(.037,.045),(.057,.034)],k.dark,18,True)
                        k.button(p,a,-12.272,z,.014,1)
        # Return rods and side caps tie the valance back to the masonry.
        for dz in (3.103,3.586):
            p.box((x,-12.346,dz),(shop.width-.48,.043,.022),k.brass)
        for s in (-1,1):
            a=x+s*(shop.width*.5-.356)
            for t in (-1,0,1):
                p.box((a,-12.332,3.338+.076*t),(.163-.021*abs(t),.036,.023),k.brass)
            q=x+s*shop.width*.25
            p.sweep([(q,-12.372,3.666),(q,-12.169,3.849),(q,-11.96,3.841),
                     (q,-11.864,3.784),(q,-11.864,3.719)],.021,k.dark,10)
            p.turned((q,-11.864,3.627),[(.158,0),(.158,.02),(.079,.077),(.044,.109)],k.green,28)
            p.turned((q,-11.864,3.603),[(.068,0),(.112,.011),(.114,.024)],k.lit,24)
            p.roll((q,-12.448,3.666),(0,1,0),[(0,.126),(.084,.126),(.104,.089)],k.brass,24,True)
        k.finish(tag+'.trim',p)
