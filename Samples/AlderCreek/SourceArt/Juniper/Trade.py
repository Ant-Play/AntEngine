"""Details that read at player height, from either side of a counter."""
import random,bpy
from math import sin,cos,pi,tau,sqrt
from mathutils import Vector
from Buildings import extend
from Coupe import typesetter
from CoachSurface import Shell,samples,arc,grain


def preserve_edge_finish(obj):
    # The existing counters and seats use an object-wide three-segment bevel.
    # Bake their original casing first so the modifier doesn't bevel every
    # sugar crystal, pastry fold, fine thread, ticket and blade of litter.
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active=obj
    bevel=next((m for m in obj.modifiers if m.type=='BEVEL'),None)
    if bevel:
        if obj.modifiers[0]!=bevel:raise ValueError('Check modifier order for '+obj.name)
        bpy.ops.object.modifier_apply(modifier=bevel.name)


def pie(p,pal):
    # Lattice over sunken fruit, fluted skirt and an amber wash along the crest.
    M=bpy.data.materials
    dough=M['Baked pastry']
    red=M['Cherry pie filling']
    browned=pal.plain('Honey egg wash',(.412,.143,.034),.498)
    sugar=pal.plain('Demerara sugar',(.76,.528,.238),.517)
    peel=pal.plain('Morello skin',(.246,.009,.017),.285)
    peel.node_tree.nodes['Principled BSDF'].inputs['Coat Weight'].default_value=.62
    x,y,z=3.16,2.07,1.376
    p.turned((x,y,z),[(.259,0),(.26,.007),(.287,.079),(.302,.083),(.303,.092),(.277,.093)],M['Brushed aluminum'],96)
    p.turned((x,y,z+.088),[(.264,0),(.269,.014),(.262,.032)],red,85)
    rng=random.Random(4114)
    for k in range(141):
        a=k*2.39996;r=.241*sqrt(k/141)
        u=x+r*cos(a);v=y+r*sin(a)
        p.oval((u,v,z+.122+rng.uniform(-.006,.001)),(.024,.023,.015),peel if k%3 else red,6,12)
    for s in (0,1):
        for i in range(-4,5):
            u=.054*i
            L=sqrt(.277**2-u*u)
            def cross(t,v):
                w=u+.014*v
                wave=(-1)**(i+s)*cos(t*pi/.054)
                h=.138+.008*wave+.0043*cos(v*pi*.5)+.0015*sin(134*t)
                return (x+(w if s else t), y+(t if s else w),z+h)
            p.sheet(samples(-L,L,66),samples(-1,1,7),cross,(0,0,1),dough)
            for k in (-1,1):
                p.hose([cross(t,k)for t in samples(-L,L,47)],.0036,browned,5)
            for j in range(17):
                xyz=cross(rng.uniform(-L,L),rng.uniform(-.95,.95))
                p.oval(xyz,(.0019,.0022,.0015),sugar,4,5)
    def pleat(a,b):
        ripple=sin(43*a+.49*sin(4*a))
        r=.27+.030*cos(b)+.006*ripple
        return (x+r*cos(a),y+r*sin(a),z+.121+.027*sin(b)+.008*ripple)
    p.sheet(arc(317),samples(0,tau,18),pleat,(-1,0,0),dough)
    p.hose([pleat(a,1.427)for a in arc(337)],.0052,browned,9)


def diner(o,pal):
    M=bpy.data.materials
    steel=M['Polished diner chrome'];ivory=M['Buttercream porcelain']
    iron=M['Ebonised appliance black'];teal=M['Sea glass counter enamel']
    cord=M['Cherry piping'];leather=M['Oxblood pleated vinyl']
    counter=o['redbird.counter']
    # The existing display stand is occupied by the chocolate cake. Set
    # today's cherry pie down to its right, between registers and place mats.
    p=Shell('Pie tin, order rail and stool welts','work.pie',.438)
    pie(p,pal)
    p.vertices=[(3.126+(x-3.16)*.634,3.558+(y-2.07)*.634,1.117+(z-1.376)*.72)for x,y,z in p.vertices]
    mark=typesetter(p)
    grain(leather,pal,'boothleather',.474,.184)
    for i in range(5):
        x,y=1.78,1.97+i*1.04
        for r,h,mat in [(.267,.617,cord),(.268,.66,cord),(.25,.689,ivory),(.214,.062,steel)]:
            p.hose([(x+r*cos(a),y+r*sin(a),h)for a in arc(76)],.0046,mat,8)
        # Ease the centre indentation around the covered button.
        p.turned((x,y,.704),[(.217,0),(.207,.007),(.16,.012),(.074,.014),(.039,.011),(.014,.008)],leather,63)
        p.turned((x,y,.709),[(.014,0),(.013,.008),(.009,.011)],cord,16)
        p.turned((x,y,.513),[(.081,0),(.092,.004),(.115,.036)],teal)
        for k in range(7):
            a=tau*k/7+.334
            p.turned((x+.246*cos(a),y+.246*sin(a),.035),[(.009,0),(.008,.013)],iron,7)
        for j in range(25):
            a=tau*j/25
            p.hose([(x+.261*cos(t),y+.261*sin(t),.679)for t in samples(a,a+.096,5)],.0017,cord,5)
        # Printed half of the actual place mat, aligned toward the stool.
        mark('Redbird',.126,lambda a,b:(2.73+b,y-.136-a,1.1252),cord,True)
    # Soda mixer anchored at the clear end of the counter.
    red=pal.plain('Cherry mixer enamel',(.347,.019,.015),.273,.212)
    red.node_tree.nodes['Principled BSDF'].inputs['Coat Weight'].default_value=.53
    x,y,z=3.516,5.413,1.118
    p.turned((x,y,z),[(.145,0),(.147,.012),(.146,.022),(.133,.043),(.097,.063)],red,51)
    p.turned((x+.078,y,z+.029),[(.041,0),(.036,.427),(.052,.496)],steel,36)
    p.oval((x-.019,y,z+.515),(.171,.105,.097),red,18,42)
    p.hose([(x-.019+.168*cos(t),y+.102*sin(t),z+.512)for t in arc(54)],.0076,steel)
    p.turned((x-.1,y,z+.157),[(.006,0),(.006,.238),(.031,.267),(.037,.301)],steel,21)
    p.turned((x-.1,y,z+.044),[(.065,0),(.062,.01),(.076,.209),(.079,.212),(.079,.22),
        (.074,.217),(.07,.21),(.061,.013)],M['Brushed aluminum'],51)
    for j in (-1,1):
        p.box((x-.063,y+.025*j,z+.61),(.036,.027,.023),iron if j<0 else ivory)
    for i in range(8):
        a=i*tau/8
        p.box((x+.078+.061*cos(a),y+.06*sin(a),z+.057),(.012,.012,.009),iron)
    mark('MALTS',.093,lambda a,b:(x-.191,y-a,z+.548+b),ivory)
    preserve_edge_finish(counter)
    extend(counter,p)
    counter['antVirtualGeometry']=True


def cinema(o,pal):
    M=bpy.data.materials
    jade=M['Bottle green enamel'];gold=M['Brushed champagne brass']
    bronze=M['Patinated bronze'];warm=M['Warm marquee opal']
    paper=pal.plain('Admission Manila stock',(.725,.527,.279),.734,double=True)
    ink=pal.plain('Block print ticket ink',(.042,.022,.011),.687,double=True)
    ruby=pal.plain('Ticket office lacquer',(.307,.027,.013),.382,.334,double=True)
    straw=pal.plain('Admission light cream',(.845,.749,.53),.341,.268,double=True)
    p=Shell('Orpheum show time and admissions','work.booth',.347)
    mark=typesetter(p)
    # Ticket stamp, serial drums and perforated stock. Front faces the street.
    for i,num in enumerate('00125'):
        u=-.406+i*.073
        mark(num,.032,lambda x,z:(u+x,1.237,1.311+z),ink)
    for j in range(3):
        for k in range(8):
            u=-.428+.046*k;v=1.101+j*.044
            p.turned((u,v,1.242),[(.014,0),(.015,.006)],ruby if k<2 else jade,17)
            mark(str(k+1),.011,lambda x,z:(u+x,v+z,1.2485),straw)
    for j in range(5):
        y=1.27+j*.038
        p.roll((.011,y,1.19),(1,0,0),[(0,.019),(.014,.018)],bronze,18,True)
    p.hose([(-.04,1.282,1.164),(.061,1.282,1.164),(.061,1.151,1.295),(.138,1.151,1.295)],.009,gold)
    p.roll((.081,1.151,1.295),(1,0,0),[(0,.015),(.052,.018),(.065,.013)],ink,24,True)
    # Sold tickets still on the polished brass sill.
    for i in range(3):
        x=-.043+.173*i
        y=.863+.053*i
        def xy(u,v):return x+u*cos(.178)-v*sin(.178),y+u*sin(.178)+v*cos(.178)
        p.panel([(*xy(a,b),1.066)for a,b in ((-.077,-.036),(.077,-.036),(.077,.036),(-.077,.036))],paper)
        for j in range(10):
            p.oval((*xy(.049,-.031+.0067*j),1.0662),(.0007,.00144,.00023),ink,4,6)
        mark('ORPHEUM',.074,lambda u,v:(*xy(u-.014,v+.01),1.0666),ruby)
        mark('ADMIT ONE',.062,lambda u,v:(*xy(u-.014,v-.014),1.0666),ink)
        mark(str(1798+i),.042,lambda u,v:(*xy(.062-v,u),1.0666),ink)
    for x in (-.85,.85):
        for z in (1.129,2.238):
            p.turned((x,.901,z),[(.046,0),(.046,.018),(.034,.026),(.028,.071)],bronze,22)
        p.turned((x,.90,1.228),[(.026,0),(.028,.029),(.026,.06)],gold,26)
    p.box((0,.899,2.155),(1.646,.092,.286),jade)
    for z in (2.03,2.271):
        p.box((0,.846,z),(1.564,.016,.005),gold)
    mark('THE LONG WAY WEST',.731,lambda x,z:(x-.32,.85,2.154+z),straw)
    mark('4.30   /   7.15',.448,lambda x,z:(x+.44,.85,2.154+z),paper)
    for i in range(19):
        x=(i-9)*.085
        p.turned((x,.898,1.984),[(.009,0),(.016,.006),(.016,.028)],bronze,16)
        p.oval((x,.898,1.979),(.014,.014,.019),warm,7,12)
    # Real circular speech grille and a narrow cash tray.
    z=1.648;x=-.068
    for r,h,mat in [(.138,.009,gold),(.121,.017,bronze),(.113,.026,ink)]:
        p.roll((x,.941-h,z),(0,-1,0),[(-.017,r),(.006,r-.002)],mat,58,True)
    for i in range(-9,10):
        h=.011*i;dx=sqrt(.116**2-h*h)
        p.tube([(x-dx,.904,z+h),(x+dx,.904,z+h)],.0026,gold,7)
    for i in (-1,1):
        p.tube([(x+i*.124,.935,z),(i*.855,.935,z)],.009,gold,12)
    # Side fascia and returning show card, also readable from inside the hall.
    for sign in (-1,1):
        p.box((sign*.872,1.719,1.728),(.042,1.134,.748),jade)
        for y in (1.157,2.282):
            p.box((sign*.875,y,1.728),(.059,.026,.77),gold)
        for z in (1.35,2.13):
            p.hose([(sign*.875,1.157,z),(sign*.862,1.73,z),(sign*.875,2.281,z)],.009,gold)
        for text,h,w,m in [('ORPHEUM',1.966,.613,gold),('ADMISSION',1.763,.484,paper),
                          ('MATINEE   75 c',1.619,.486,straw),('EVENINGS   1.25',1.486,.511,straw)]:
            mark(text,w,lambda u,v:(sign*.895,1.719+sign*u,h+v),m)
    preserve_edge_finish(o['orpheum.lobby'])
    extend(o['orpheum.lobby'],p)


def seats(o,pal):
    M=bpy.data.materials
    iron=M['Public bench cast ends'];brass=M['Street lamp rim bronze']
    wood=M['Public bench oiled slats']
    ink=pal.plain('Park seat engraving',(.032,.022,.019),.542,.36,double=True)
    light=pal.plain('Worn slat endgrain',(.319,.176,.067),.862,double=True)
    olive=pal.plain('Dry oak leaves',(.371,.142,.022),.768,double=True)
    grain(iron,pal,'granulated-iron',.572,.144)
    rng=random.Random(84677)
    for index,(x,y)in enumerate([(-2.85,-1.66),(4.29,-2.07)]):
        p=Shell('Foundry work and weathering','work.foundry',.545)
        mark=typesetter(p)
        mark('ALDER CREEK    -    PARKS',.224,lambda u,v:(x+u,y+.273,.92+v),ink)
        for s in (-1,1):
            u=x+s*.764
            # Wrought C-scrolls and the cast foliate rosette in the end plate.
            for direction in (-1,1):
                path=[]
                for a in samples(0,tau*1.256,44):
                    r=.069-.0065*a
                    path.append((u,y+.077*direction+direction*r*sin(a),.334+r*cos(a)))
                p.hose(path,.0085,iron,8)
                p.roll((u,y+.072*direction,.335),(s,0,0),[(-.009,.011),(.009,.018),(.013,.010)],brass,13,True)
            p.hose([(u,y+.182*cos(a),.269+.138*sin(a))for a in arc(48)],.0117,iron,8)
            p.hose([(u,y-.207,.337),(u,y,.30),(u,y+.207,.337)],.012,iron,8)
            for j in range(6):
                for t in range(4):
                    h=y-.1975+j*.079+rng.uniform(-.03,.03)
                    p.tube([(x+s*.866,h,.477+.004*t),(x+s*.866,h+.014,.478+.004*t)],.00086,light,5)
        for j in range(4):
            z=.662+.086*j
            for k in range(23):
                a=rng.uniform(-.832,.762)
                side=-1 if k%4 else 1
                h=z+rng.choice((-.0325,.0325))+.0016*sin(a*15)
                v=y+.286+j*.012+side*.0227
                p.hose([(x+a+t*.039,v,h+.00122*sin(4*t)) for t in samples(0,1,4)],rng.uniform(.00042,.00137),
                    light if k%3 else ink,5)
        for j in range(22):
            a=rng.uniform(-.742,.718)
            h=.509 if j<6 else .0283
            v=y+rng.uniform(.069,.166) if j<6 else y+rng.uniform(-.284,.254)
            p.sheet(samples(0,1,12),[-1,0,1],lambda t,q:(x+a+.093*t,v+.024*q*sin(pi*t)+.037*t,
                    h+.009*sin(pi*t)+.003*q*q), (0,0,1),olive)
        bench=o['district.street.bench.'+str(index).zfill(2)]
        preserve_edge_finish(bench)
        extend(bench,p)


def build(group,export,o,pal,work):
    {'Redbird':diner,'Orpheum':cinema,'PublicRealm':seats}[group](o,pal)

