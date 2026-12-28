"""The four elevations of the lunch car and the original railway dining room."""
from math import sin,cos,tau,pi,sqrt,exp
from CoachSurface import samples,arc
from Panels import Panel
from Buildings import extend
from Banquettes import BAYS,renew
from Coupe import typesetter
import bpy

def applied(obj,p):
    # Bake only existing modifiers at their authored scale. Millimetre screws
    # and new trim must never inherit the 22 mm wall bevel.
    if obj.modifiers:
        bpy.context.view_layer.update()
        dg=bpy.context.evaluated_depsgraph_get()
        mesh=bpy.data.meshes.new_from_object(obj.evaluated_get(dg),
                            preserve_all_data_layers=True,depsgraph=dg)
        obj.modifiers.clear()
        obj.data=mesh
    extend(obj,p)

def bead(p,cx,y,cz,a,b,r,wire,m):
    path=[]
    for j,(sx,sz) in enumerate(((1,1),(-1,1),(-1,-1),(1,-1))):
        path.extend((cx+sx*(a-r)+r*cos(t),y,cz+sz*(b-r)+r*sin(t))for t in samples(j*pi*.5,(j+1)*pi*.5,7))
    p.sweep(path+path[:1],wire,m,9)

def rivet(p,f,x,y,z,r=.009,s=-1):
    p.roll((x,y,z),(0,s,0),[(0,r),(.002,r),(.0037,.84*r),(.005,.517*r)],f.steel,15,True)
    p.box((x,y+s*.0051,z),(1.11*r,.0009,.191*r),f.ink)

def menu(o,f):
    p=Panel('Daily bill of fare','specials',.619)
    x=-1.76
    p.press([(1.216,x,7.71,1.82,.087,.053),(1.23,x,7.71,1.848,.103,.061),
        (2.785,x,7.71,1.848,.103,.061),(2.80,x,7.71,1.828,.094,.056)],f.base)
    p.box((x,7.598,2.009),(3.628,.061,1.523),f.jade)
    for w,h,y,r,m in ((1.83,.786,7.618,.018,f.brass),(1.801,.753,7.57,.011,f.brass),
                       (1.786,.739,7.564,.005,f.bone)):
        bead(p,x,y,2.01,w,h,.038,r,m)
    f.print_area(p,'board',lambda u,v:(x+3.555*(u-.5),7.562,2.01+1.469*(v-.5)))
    for j in range(4):
        lettering=o['redbird.menu.'+str(j)]
        lettering.location=(x-1.057,7.556,2.01+1.469*(.5-(246,368,499,631)[j]/852))
        lettering.scale*= (.479 if j==0 else .719)
    for s in (-1,1):
        for z in (1.299,2.716):
            rivet(p,f,x+s*1.741,7.558,z,.014)
    # Picture lights with knurled ends, short brass arms and ceramic diffusers.
    for cx in (-2.818,-1.764,-.71):
        for dx in (-.266,.266):
            p.sweep([(cx+dx,7.725,2.749),(cx+dx,7.719,2.862),(cx+dx,7.681,2.897),
                (cx+dx,7.48,2.897),(cx+dx,7.436,2.863)],.011,f.brass,10)
        p.roll((cx,7.416,2.852),(1,0,0),[(-.422,.038),(-.414,.057),(-.404,.063),
               (.404,.063),(.414,.057),(.422,.038)],f.jade,28,True)
        p.roll((cx,7.422,2.806),(1,0,0),[(-.387,.024),(.387,.024)],f.glow,22,True)
        for s in (-1,1):p.roll((cx+s*.39,7.416,2.852),(s,0,0),[(0,.063),(.018,.063),(.028,.054)],f.brass,30,True)
    p.box((x,7.557,1.244),(3.582,.162,.037),f.base)
    p.sweep([(x-1.78,7.476,1.249),(x+1.78,7.476,1.249)],.009,f.brass,10)
    for i in range(4):
        p.roll((-1.046+i*.096,7.508,1.272),(1,.117*sin(i*9),0),[(0,.007),(.061,.007)],f.bone,12,True)
    renew(o['redbird.menu'],p)

def room(p,f):
    # Recessed panels installed below the sill and the old advertisement.
    for x0,x1 in ((-5.18,1.485),(3.186,5.119)):
        n=round((x1-x0)/.582)
        for i in range(n):
            span=(x1-x0)/n
            x=x0+span*(i+.5)
            p.box((x,7.766,.527),(span-.009,.072,1.042),f.jade)
            bead(p,x,7.721,.552,span*.425,.399,.031,.009,f.base)
            bead(p,x,7.715,.552,span*.407,.39,.026,.0033,f.brass)
        for z in (.1,.961,1.029):
            p.sweep([(x0,7.71,z),(x1,7.71,z)],.019,f.chrome,10)
        p.box(((x1+x0)/2,7.697,.049),(x1-x0,.067,.098),f.black)
    for i in range(12):
        y=.493+i*.632
        p.box((-5.068,y,.542),(.016,.596,.774),f.near)
        for dz in (-.4,.4):
            p.sweep([(-5.051,y-.31,.544+dz),(-5.051,y+.308,.544+dz)],.0087,f.steel,9)
        p.sweep([(-5.05,y-.313,.128),(-5.05,y-.313,.964)],.01,f.base,8)
    for s in (-1,1):
        for z in (1.401,2.93):
            p.sweep([(-5.046,1.825,z),(-5.046,6.432,z)],.0086,f.brass,10)
        y=4.13+s*2.293
        p.sweep([(-5.046,y,1.401),(-5.046,y,2.93)],.0086,f.brass,10)
    # The ray clock keeps the original hands. Add a bevelled bezel, scales
    # and a dial cap. All three sit behind the raised minute hand.
    for r,m in ((.286,f.brass),(.272,f.chrome),(.261,f.base)):
        p.sweep([(.55+r*cos(a),7.591,2.25+r*sin(a))for a in arc(96)],.0072,m,8)
    for j in range(60):
        a=tau*j/60
        if j%5:
            p.sweep([(.55+r*sin(a),7.599,2.25+r*cos(a))for r in (.237,.251)],.0022,f.black,6)
        else:
            p.oval((.55+.47*sin(a),7.659,2.25+.47*cos(a)),(.019,.014,.019),f.brass,7,12)
    p.roll((.55,7.588,2.25),(0,-1,0),[(0,.027),(.02,.024),(.025,.012)],f.enamel,28,True)
    # Opaline valance lighting over the glazing. Keep the strips out of
    # the door arc and above the curtain rail.
    for x in (-2.347,2.347):
        p.box((x,.403,2.491),(1.689,.227,.076),f.jade)
        p.box((x,.435,2.446),(1.523,.154,.029),f.glow)
        for s in (-1,1):
            p.sweep([(x+s*.757,.148,2.578),(x+s*.757,.419,2.578),
                     (x+s*.757,.42,2.521)],.015,f.steel,9)
    # Shade collars, fastening rings and polished brass cable cleats.
    for y in BAYS:
        for x in (-3.77,2.17):
            p.turned((x,y,3.411),[(.019,0),(.021,.031),(.041,.052),(.104,.074),(.106,.101)],f.jade,36)
            p.turned((x,y,2.671),[(.043,0),(.046,.02),(.026,.037),(.023,.108)],f.brass,24)
            for z,r in ((2.525,.245),(2.548,.254),(2.572,.222)):
                p.sweep([(x+cos(a)*r,y+sin(a)*r,z)for a in arc(54)],.0051,f.brass,7)
    for s in (-1,1):
        x=2.30+s*.821
        p.box((x,7.769,1.117),(.084,.094,2.23),f.jade)
        p.box((x,7.707,.224),(.086,.036,.439),f.steel)
        p.sweep([(x,7.718,.467),(x,7.718,2.192)],.009,f.brass,8)
        for z in (.052,.398,1.999):rivet(p,f,x,7.689,z,.007)
    p.box((2.30,7.741,2.254),(1.724,.127,.105),f.jade)
    p.box((2.30,7.668,2.411),(.44,.075,.183),f.steel)
    p.box((2.30,7.624,2.411),(.413,.018,.163),f.ceramic)
    typesetter(p)('EXIT',.274,lambda u,v:(2.30+u,7.611,2.41+v),f.emergency)

def front(p,f):
    for s in (-1,1):
        cx=3.04*s
        # Chrome rockers, stone splash base, and six countersunk screws per strip.
        p.box((cx,-.093,.079),(4.634,.15,.136),f.black)
        for z in (.041,.136,.163,.909,.945):
            p.sweep([(cx-2.292,-.162,z),(cx+2.292,-.162,z)],.009,f.chrome,9)
        for j in range(8):
            x=s*(1.015+j*.575)
            p.box((x,-.141,.539),(.568,.039,.735),f.jade)
            bead(p,x,-.166,.539,.258,.334,.042,.0088,f.near)
            if j%4==0:
                p.box((x,-.172,.53),(.409,.026,.431),f.black)
                for k in range(8):
                    z=.343+.053*k
                    p.sweep([(x-.219,-.175,z+.022),(x-.203,-.203,z),
                             (x+.203,-.203,z),(x+.219,-.175,z+.022)],.011,f.chrome,9)
                    p.box((x,-.189,z+.014),(.395,.031,.016),f.steel)
                bead(p,x,-.189,.533,.217,.229,.032,.008,f.chrome)
            else:
                # Swaged centre with a fluted peripheral reveal and stainless eyeline.
                for k in range(-3,4):
                    a=x+k*.053
                    z=.733-.043*abs(k)
                    p.sweep([(a,-.166,.278),(a,-.173,.289),(a,-.173,z),(a,-.165,z+.012)],
                             .011,f.near,9)
                for z in (.225,.848):
                    for a in (x-.213,x+.213):rivet(p,f,a,-.167,z,.0074)
        for z in (.194,.846):
            p.sweep([(cx-2.296,-.174,z),(cx+2.296,-.174,z)],.0064,f.brass,8)
        # Back the previously cantilevered Foundry louvres with a return box.
        # Coordinates include the asymmetry of the original pressed covers.
        bx=-4.98 if s<0 else 4.988
        p.press([(.381,bx,-.215,.398,.114,.027),(.392,bx,-.215,.411,.12,.037),
                 (.882,bx,-.215,.411,.12,.037),(.893,bx,-.215,.398,.114,.027)],f.jade)
        p.box((bx,-.338,.637),(.746,.012,.439),f.black)
        bead(p,bx,-.351,.637,.398,.242,.031,.009,f.chrome)
        for a in (-1,1):
            for z in (.419,.855):rivet(p,f,bx+a*.374,-.344,z,.0086)
        # Entry pilasters, groove plates and a returned foot, outside the door sweep.
        x=s*.763
        p.box((x,-.146,1.251),(.122,.206,2.486),f.jade)
        p.box((x,-.256,.243),(.122,.028,.454),f.steel)
        for a in (-.056,-.032,.032,.056):
            p.sweep([(x+a,-.259,.485),(x+a,-.259,2.425)],.0065,f.chrome,8)
        for z in (.051,.439,.514,2.373):rivet(p,f,x,-.272,z,.0091)
        for j in range(3):
            cx1=s*(.788+.056*j)
            p.sweep([(cx1,-.312,2.449),(cx1,-.336,2.464),(cx1,-.336,2.504)],.009,f.brass,7)
        # Raised porcelain house medallion and horizontal wings on the central panel.
        x=s*2.741
        for z,width in ((.468,.45),(.535,.531),(.602,.448)):
            p.sweep([(x-width,-.204,z),(x+width,-.204,z)],.017,f.chrome,11)
        for offset,r,m in ((.20,.193,f.chrome),(.219,.17,f.base),(.236,.16,f.enamel)):
            p.roll((x,-offset,.535),(0,-1,0),[(0,r),(.011,r),(.016,r-.006)],m,52,True)
        typesetter(p)('R',.204,lambda u,v:(x+u,-.257,.531+v),f.bone,True)
        # Vertical joint in the glazed bay has a gasket, a backing bar and domed fasteners.
        for j in range(5):
            x=cx-2.28+j*1.14
            y=-.051-.21*sin(pi*j/4)
            p.sweep([(x,y-.012,1.006),(x,y-.012,2.41)],.0154,f.black,10)
            p.sweep([(x,y-.025,1.006),(x,y-.025,2.41)],.0091,f.chrome,9)
            for z in (1.085,1.921,2.326):rivet(p,f,x,y-.035,z,.0062)
        for z in (.948,.966,.986):
            p.sweep([(cx+4.56*(t-.5),-.061-.207*sin(pi*t),z)for t in samples(0,1,56)],.012,f.steel,9)
        # Preserve the letter board. Give the roofline and the projecting blade
        # proper mounting saddles, moulded flashings and a standing seam.
        for j in range(6):
            x=s*(.985+j*.786)
            p.box((x,-.078,3.707),(.035,.34,.056),f.steel)
            p.sweep([(x,-.238,3.697),(x,-.311,3.582)],.011,f.chrome,8)
            rivet(p,f,x,-.26,3.697)
    p.box((0,-.097,.008),(1.327,.366,.016),f.steel)
    for i in range(8):
        p.box((0,-.251+.032*i,.0165),(1.291,.007,.003),f.black)
    for x in (-.554,.554):
        for y in (-.219,-.063):
            p.turned((x,y,.017),[(.007,0),(.007,.0011)],f.chrome,12)
    p.box((0,-.217,2.448),(1.419,.176,.137),f.jade)
    p.box((0,-.316,2.446),(1.231,.026,.114),f.base)
    typesetter(p)('WELCOME',.628,lambda u,v:(u,-.332,2.449+v),f.ceramic)
    for s in (-1,1):
        for j in range(2):p.sweep([(s*.384,-.335,2.441+.019*j),(s*.574,-.335,2.441+.019*j)],.0048,f.brass,7)

def lamp(p,f,x,y,z):
    # Goose-neck bulkhead with porcelain shade and spun guard. Faces +Y.
    p.roll((x,y,z),(0,1,0),[(0,.091),(.036,.089),(.045,.061)],f.base,32,True)
    p.sweep([(x,y+.021,z),(x,y+.116,z),(x,y+.184,z+.042),(x,y+.229,z+.047),
             (x,y+.27,z+.016),(x,y+.27,z-.051)],.017,f.black,11)
    p.turned((x,y+.27,z-.171),[(.162,0),(.166,.012),(.149,.026),(.107,.048),
               (.071,.093),(.041,.107),(.038,.148)],f.jade,42)
    p.sweep([(x+.164*cos(a),y+.27+.164*sin(a),z-.165)for a in arc(40)],.005,f.steel,7)
    p.oval((x,y+.27,z-.18),(.067,.067,.076),f.glow,10,18)
    for a in arc(6)[:-1]:
        p.sweep([(x+r*cos(a),y+.27+r*sin(a),z+h)for h,r in ((-.161,.083),(-.228,.08),(-.26,.047),(-.267,.006))],.0034,f.black,6)

def service_side(p,f,side):
    # Work in local XY with the viewer along positive Y, then rotate back
    # onto the two brick elevations. Keep the walkway clear under 2.1 m.
    t=len(p.vertices)
    for x in (-3.707,-.748,3.361):
        p.sweep([(x,.098,.206),(x,.064,.315),(x,.064,3.22),(x,.093,3.318),
                 (x,.147,3.385),(x,.147,3.525)],.043,f.zinc,14)
        for z in (.317,1.117,2.522,3.231):
            p.turned((x,.064,z),[(.048,0),(.05,.008),(.05,.048),(.047,.057)],f.steel,23)
            p.box((x,.023,z+.027),(.146,.046,.035),f.zinc)
            for s in (-1,1):rivet(p,f,x+s*.061,.049,z+.027,.008,1)
    for z in (.127,.189,3.249,3.402):
        p.sweep([(-3.956,.031,z),(3.956,.031,z)],.013,f.zinc,9)
    p.box((0,.009,.077),(7.976,.057,.154),f.base)
    for j in range(5):
        x=-3.2+j*1.6
        p.box((x,.07,3.457),(1.597,.152,.15),f.jade)
        p.sweep([(x-.787,.154,3.521),(x+.787,.154,3.521)],.018,f.steel,9)
        for s in (-1,1):
            p.sweep([(x+.762*s,.015,3.337),(x+.762*s,.153,3.364),
                (x+.762*s,.164,3.509)],.012,f.black,8)
    for j in range(3):
        x=1.123+j*.698
        p.box((x,.034,2.573),(.648,.059,.698),f.black)
        bead(p,x,.078,2.573,.314,.343,.024,.023,f.zinc)
        for k in range(9):
            z=2.278+.0696*k
            p.box((x,.082,z),(.574,.073,.017),f.zinc)
            p.sweep([(x-.287,.118,z-.008),(x+.287,.118,z-.008)],.012,f.steel,8)
        for sx in (-1,1):
            for h in (-1,1):rivet(p,f,x+.302*sx,.103,2.573+h*.333,.011,1)
    for x,key in ((-2.925,'pie'),(-1.676,'roast')):
        if side<0:key='menu' if key=='roast'else 'pie'
        p.box((x,.027,1.967),(1.066,.054,1.629),f.base)
        f.print_area(p,key,lambda u,v:(x-1.029*(u-.5),.056,1.967+1.597*(v-.5)))
        bead(p,x,.058,1.967,.526,.813,.023,.011,f.brass)
        for dx in (-.456,.456):
            for z in (1.251,2.681):rivet(p,f,x+dx,.058,z,.014,1)
        lamp(p,f,x,.012,3.072)
    # Electrical service, knockouts, register, weather heads and conduit bends.
    x=.271 if side>0 else .874
    p.box((x,.046,1.496),(.493,.092,.663),f.zinc)
    p.box((x,.102,1.496),(.463,.034,.632),f.steel)
    p.box((x,.096,1.841),(.537,.16,.044),f.zinc)
    p.roll((x,.116,1.639),(0,1,0),[(0,.128),(.038,.128),(.041,.121),(.043,.106)],f.black,40,True)
    p.roll((x,.157,1.639),(0,1,0),[(0,.104),(.012,.102)],f.ceramic,40,True)
    p.box((x,.17,1.662),(.134,.009,.041),f.black)
    typesetter(p)('04732',.102,lambda u,v:(x-u,.177,1.66+v),f.ceramic)
    for j in range(5):
        p.box((x,.123,1.244+.026*j),(.307,.016,.009),f.black)
    for j in range(3):
        a=x-.134+.079*j
        p.sweep([(a,.057,.073),(a,.057,1.193)],.021 if j==0 else .015,f.zinc,10)
        p.sweep([(a,.056,1.803),(a,.057,2.873+.075*j),
            (a-.034,.057,2.953+.075*j),(a-.104,.057,2.981+.075*j),(-.705,.057,2.981+.075*j)],.014,f.zinc,9)
    p.pose(t,side*5.399,4,0,-side*pi/2)

def loading(p,f):
    # The delivery door swings inside this 1.52 metre opening.
    for s in (-1,1):
        x=2.3+s*.841
        p.box((x,8.032,1.143),(.127,.109,2.286),f.jade)
        p.box((x,8.094,.352),(.117,.028,.694),f.zinc)
        p.sweep([(x,8.108,.721),(x,8.108,2.227)],.010,f.steel,9)
        for z in (.078,.619,2.17):rivet(p,f,x,8.112,z,.012,1)
    p.box((2.30,8.056,2.272),(1.807,.168,.143),f.jade)
    p.box((2.30,8.098,2.517),(1.014,.075,.371),f.black)
    f.print_area(p,'delivery',lambda u,v:(2.30-.966*(u-.5),8.137,2.514+.366*(v-.5)))
    bead(p,2.3,8.142,2.514,.487,.183,.023,.012,f.chrome)
    for s in (-1,1):
        lamp(p,f,2.30+s*1.201,8.,2.44)
        x=2.30+s*1.29
        p.sweep([(x,8.032,2.8),(x,8.633,2.80),(x,8.878,2.769)],.023,f.zinc,10)
        p.sweep([(x,8.03,3.337),(x,8.831,2.831)],.016,f.zinc,9)
    p.box((2.3,8.434,2.799),(2.921,.923,.05),f.jade)
    for j in range(16):
        x=.853+j*.193
        p.sweep([(x,8.012,2.847),(x,8.892,2.828)],.018,f.zinc,8)
    p.box((2.3,8.917,2.765),(2.987,.064,.105),f.jade)
    p.sweep([(.81,8.946,2.719),(3.79,8.946,2.719)],.014,f.chrome,10)
    for x in (-4.84,.218,4.796):
        p.sweep([(x,8.07,.13),(x,8.07,3.243),(x,8.126,3.387),(x,8.126,3.532)],.051,f.zinc,14)
        for z in (.231,.661,2.284,3.149):
            p.turned((x,8.07,z),[(.058,0),(.059,.012),(.059,.037),(.053,.048)],f.steel,22)
    for x in (-4.03,-1.528):
        lamp(p,f,x,8.015,3.243)
    # Rear wall return and sill flashings stop short of both hinges.
    for x1,x2 in ((-5.38,1.385),(3.218,5.368)):
        p.box(((x1+x2)/2,8.017,.105),(x2-x1,.048,.21),f.base)
        p.sweep([(x1,8.04,.225),(x2,8.04,.225)],.013,f.steel,9)
    for z in (3.453,3.498):
        p.sweep([(-5.384,8.078,z),(5.376,8.078,z)],.025,f.zinc,10)
    # Anti-slip raised chevrons on a narrow threshold, no step up into the aisle.
    p.box((2.3,8.042,.007),(1.501,.19,.014),f.steel)
    for i in range(22):
        x=1.589+i*.067
        p.sweep([(x,8.007,.015),(x+.022,8.05,.015),(x,8.093,.015)],.003,f.black,6)

def elevations(o,f):
    f.zinc=f.milled('Galvanised sheet and conduit',(.489,.484,.46),.493,.76,263)
    f.near=f.milled('Reed green ribs',(.116,.427,.387),.316,.271,193)
    f.emergency=f.palette.plain('Milk glass exit lettering',(.67,.035,.011),.274,0,(.497,.018,.007))
    menu(o,f)
    p=Panel('Riveted pressed-steel returns','fabric',.617)
    room(p,f)
    front(p,f)
    for s in (-1,1):service_side(p,f,s)
    loading(p,f)
    applied(o['redbird.shell'],p)
    return ['redbird.menu','redbird.shell']
