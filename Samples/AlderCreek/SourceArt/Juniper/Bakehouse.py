"""Marigold. Glazed swinging door, shop floor and the working side of the counter."""
from math import sin,cos,tau,pi,hypot,atan2,exp
import bpy, random
import numpy as np
from Buildings import extend,prune
from CoachSurface import Shell,samples
from TownMaterials import tile_noise,png
from Coupe import typesetter
from mathutils import Vector

C=-.44


def doorway(o,pal):
    front=o['street.bakery.joinery']
    glass=o['street.bakery.glazing']
    props=o['street.bakery.stock']
    def opening(m,a,b):
        return abs((a.x+b.x)*.5-C)<.26 and b.z<2.38 and a.y>-.19 and b.y<.21
    if prune(front,opening)!=96:raise ValueError('Changed centre mullion or door hardware')
    if prune(glass,lambda m,a,b:abs((a.x+b.x)*.5-C)<.013 and b.z<2.5)!=4:raise ValueError('Unexpected central glass')
    # Relocate the hanging hours to the fixed light next to the door. Keep
    # its existing readable type object, including the original export key.
    grime=prune(props,lambda m,a,b:m=='Limestone salts and dust' and abs((a.x+b.x)*.5-C)<.012 and b.z<.22)
    if not grime:raise ValueError('Door apron missing')
    for v in props.data.vertices:
        x,y,z=v.co
        if -.30<x<.25 and 1.52<z<2.02 and .057<y<.13:
            v.co.x+=1.175
            v.co.z+=.276
    notice=o['street.bakery.notice']
    notice.location.x+=1.175
    notice.location.z+=.276
    props.data.update()
    # Move the menu board, including the lettering, out of the approach.
    board=o['street.menu']
    for v in board.data.vertices:
        if v.co.x<0:v.co.x-=.867
    board.data.update()
    o['street.menu.heading.0'].location.x-=.867
    p=Shell('Marigold jambs','work.marigold',.642)
    old=bpy.data.materials
    wood=old['bakery painted millwork'];brass=old['Aged copper coping']
    dark=old['Cast iron mullions'];stone=old['Indiana limestone']
    nickel=old['Weathered zinc downpipe']
    for sign in (-1,1):
        x=C+sign*.786
        p.box((x,.096,1.201),(.225,.184,2.355),wood)
        p.box((x,.015,1.202),(.164,.074,2.287),brass)
        for z,h in ((.33,.489),(1.437,1.622)):
            p.box((x,-.028,z),(.123,.029,h),wood)
            p.box((x,.192,z),(.151,.029,h),wood)
            for i in (-1,1):
                p.tube([(x+.054*i,-.043,z-h*.489),(x+.054*i,-.043,z+h*.489)],.0049,brass,10)
        for j in range(4):
            p.roll((x,-.045,.138+.59*j),(0,-1,0),[(0,.010),(.0035,.010),(.006,.006)],nickel,16,True)
        p.box((C+.677*sign,.091,1.174),(.023,.128,2.32),dark)
        p.box((C+.663*sign,.045,1.182),(.014,.008,2.306),brass)
    p.box((C,.086,2.361),(1.41,.256,.062),wood)
    p.box((C,.037,2.333),(1.354,.104,.014),dark)
    # Insert a low, walkable saddle above the original limestone step.
    p.box((C,.067,.023),(1.353,.28,.009),brass)
    for j in range(9):p.box((C,-.035+.024*j,.028),(1.327,.004,.0018),nickel)
    for dx in (-.61,0,.61):
        for y in (-.047,.171):p.turned((C+dx,y,.026),[(.009,0),(.007,.004)],dark,12)
    # Spring-mounted bell above the active leaf, clear of the swing.
    p.box((C+.45,.23,2.356),(.071,.048,.1),brass)
    p.tube([(C+.45,.23,2.379),(C+.45,.311,2.393),(C+.45,.343,2.347)],.006,brass)
    p.turned((C+.45,.343,2.274),[(.065,0),(.067,.003),(.052,.011),(.041,.035),(.029,.059),(.006,.069)],brass,36)
    p.oval((C+.45,.343,2.276),(.014,.014,.018),dark,9,16)
    extend(front,p)


def tesserae(pal,n=2048):
    # Rectified ten-centimetre encaustic tile. Use a slightly polished
    # walking path elsewhere in the floor through an inlaid brass runner.
    prefix='marigold-415-'+str(n)
    paths=[pal.cache/(prefix+'-'+suffix+'.png') for suffix in ('Albedo','Normal','ORM')]
    if not all(path.exists()for path in paths):
        rng=np.random.default_rng(415)
        speckle=rng.normal(size=(n,n)).astype(np.float32)
        broad=tile_noise(n,31,36,rng)
        fine=tile_noise(n,162,166,rng)
        u,v=np.meshgrid(np.arange(n,dtype=np.float32)*18/n,np.arange(n,dtype=np.float32)*18/n)
        iu=np.floor(u);iv=np.floor(v)
        x=u-iu-.5;y=v-iv-.5
        dist=np.minimum(.5-np.maximum(abs(x),abs(y)),(.84-abs(x)-abs(y))*.707)
        chip=(speckle<-1.38)&(fine<-.23)
        edge=np.clip((dist+.007*fine-.008-.008*chip)*35,0,1)
        variation=rng.uniform(.888,1.034,(18,18)).astype(np.float32)[iv.astype(int),iu.astype(int)]
        cream=np.array([.781,.714,.603],np.float32)
        green=np.array([.193,.332,.294],np.float32)
        color=np.where((((iu+iv)%2)==0)[:,:,None],cream,cream*.928)
        glazing=variation+.024*fine+.033*broad+.027*speckle-.204*chip
        color=color*glazing[:,:,None]
        diamond=np.clip((abs(x)+abs(y)-.871)*50,0,1)
        lines=np.maximum(edge,diamond)
        mix=color*edge[:,:,None]+diamond[:,:,None]*green*glazing[:,:,None]
        mix+=(1-lines)[:,:,None]*(.397+.036*speckle)[:,:,None]
        strength=.57*lines-.13*chip+.017*speckle+.053*broad+.042*fine
        dx=(np.roll(strength,1,1)-np.roll(strength,-1,1))*.63
        dy=(np.roll(strength,1,0)-np.roll(strength,-1,0))*.63
        normals=np.stack([dx,dy,np.ones_like(dx)],axis=-1)
        normals/=np.linalg.norm(normals,axis=-1,keepdims=True)
        gloss=.726-.272*lines+.095*broad+.096*fine+.03*speckle+.121*chip
        orm=np.stack([.819+.181*lines,gloss,np.zeros_like(lines)],axis=-1)
        for file,a in zip(paths,[mix,normals*.5+.5,orm]):
            png(file,np.rint(np.clip(a,0,1)*255).astype(np.uint8))
    return pal.surface('Porcelain - pieced marigold and jade','marigold',415,size=n,virtual=True)


def floor(p,mark,pal):
    tile=tesserae(pal)
    M=bpy.data.materials
    steel=M['Study ebonised steel'];gold=M['Study varnished brass']
    walnut=M['Study aged oak'];pearl=M['Study oyster stoneware']
    deep=M['Study bottle enamel'];red=M['Study fired vermilion']
    p.panel([(-3.278,.189,.026),(2.399,.189,.026),(2.399,2.46,.026),(-3.278,2.46,.026)],tile,
        [(x/1.8,y/1.8)for x,y in [(-3.278,.189),(2.399,.189),(2.399,2.46),(-3.278,2.46)]])
    p.box((C,.54,.0208),(1.367,.733,.008),walnut)
    for j in range(2):
        for y in (.267,.779,1.886):
            p.box((C,y+.045*j,.027),(5.593,.013,.0014),gold if j else deep)
    # Worn inlaid customer medallion. A ring of individually placed,
    # wedge-shaped stones surrounds the fluted brass name.
    x,y=C,1.324
    p.turned((x,y,.0263),[(.469,0),(.466,.0021)],deep,98)
    for k in range(92):
        a=k*tau/92
        for i in range(3):
            lo=.371+i*.028
            points=[(x+r*cos(a+b),y+r*sin(a+b),.0291)for r,b in
                [(lo,.001),(lo+.026,.001),(lo+.026,tau/92-.001),(lo,tau/92-.001)]]
            p.panel(points,(red if k%8<2 else pearl)if i==1 else gold if i==0 else pearl)
    mark('Marigold',.624,lambda u,v:(x+u,y+v+.017,.0304),gold,True)
    mark('B A K E   H O U S E',.361,lambda u,v:(x+u,y+v-.151,.0303),pearl)
    for i in (-1,1):
        for j in range(3):
            p.oval((x+i*(.066-.019*j),y+.196+j*.031,.03),(.022,.012,.0012),gold,6,11)
    p.box((C,2.009,.086),(5.256,.057,.11),walnut)
    for xx in (-3.161,2.28):
        p.turned((xx,1.853,.029),[(.078,0),(.083,.009),(.051,.026),(.041,.036),(.031,.078),(.024,.117)],steel)
        p.turned((xx,1.853,.144),[(.019,0),(.015,.042),(.015,1.006),(.034,1.032)],gold)
    p.tube([(-3.161,1.853,.183),(2.28,1.853,.183)],.024,gold,26)
    for xx in (-2.94,-1.92,-.44,1.04,2.08):
        p.tube([(xx,1.853,.183),(xx,2.074,.183)],.015,gold,16)
    # Capped backs and lower cupboards behind both glazed pastry cases.
    for side in (-1,1):
        x=C+side*6.32/3
        p.box((x,.481,.403),(1.845,.442,.751),deep)
        for slot in (-.437,.437):
            p.box((x+slot,.713,.409),(.833,.042,.674),walnut)
            p.box((x+slot,.742,.408),(.704,.029,.518),deep)
            p.tube([(x+slot+f,.735+v,.648)for f,v in [(-.072,0),(-.072,.053),(.072,.053),(.072,0)]],.008,gold)
        for z in (.816,1.401):
            p.box((x,.491,z),(1.803,.489,.039),walnut)
            p.box((x,.741,z),(1.827,.021,.043),gold)
        for u in (-.906,.906):
            p.box((x+u,.69,1.396),(.047,.047,1.279),deep)
        for f in (0,1):
            p.box((x,.69,.916+f*.973),(1.838,.049,.036),deep)


def scale(p,mark,x,y,z,m):
    gold,steel,iron,red,milk,wood,green=m
    def local(u,v,h):return x+u,y+v,z+h
    for dx in (-1,1):
        for dy in (-1,1):
            p.turned(local(.169*dx,.127*dy,0),[(.021,0),(.022,.016),(.015,.024)],iron,16)
    p.box(local(0,0,.043),(.391,.321,.047),red)
    p.box(local(0,0,.073),(.379,.309,.013),gold)
    p.turned(local(0,.04,.079),[(.145,0),(.144,.027),(.119,.054),(.107,.087),(.066,.198),(.063,.301),(.047,.37)],red,52)
    axis=local(0,-.064,.232)
    p.roll(axis,(0,-1,0),[(-.037,.087),(-.016,.128),(.026,.151),(.047,.146)],red,74,True)
    p.roll(axis,(0,-1,0),[(.041,.151),(.068,.151),(.075,.144),(.075,.138),(.06,.133)],gold,92)
    p.roll(axis,(0,-1,0),[(.046,.137),(.056,.137)],milk,76,True)
    for j in range(81):
        a=pi*(1.23-j*.01825)
        vec=Vector((cos(a),0,sin(a)))
        c=Vector(axis)+Vector((0,-.058,0))
        p.hose([c+vec*(.105 if j%10==0 else .118),c+vec*.127],.00157 if j%10==0 else .00066,iron,6)
        if j%10==0:
            mark(str(j//10),.009,lambda u,h:local(u+.091*cos(a),-.124,.232+h+.091*sin(a)),iron)
    mark('ALDER',.066,lambda u,h:local(u,-.125,.193+h),red)
    mark('L B',.027,lambda u,h:local(u,-.125,.171+h),iron)
    p.roll(axis,(0,-1,0),[(.058,.013),(.066,.013),(.068,.01)],gold,18,True)
    p.tube([local(.021,-.129,.214),local(-.083,-.129,.303)],.0033,red,9)
    p.turned(local(0,.033,.421),[(.021,0),(.022,.02),(.095,.024),(.151,.052),(.209,.087),
        (.209,.091),(.202,.093),(.149,.06),(.091,.032)],steel,76)
    p.oval(local(0,.03,.513),(.145,.102,.066),wood,18,34)


def brass_bell(p,x,y,m):
    gold,steel,iron,*_=m
    p.turned((x,y,1.066),[(.067,0),(.067,.009),(.062,.015),(.049,.021)],iron)
    p.turned((x,y,1.09),[(.056,0),(.056,.004),(.053,.019),(.05,.027),(.04,.035),(.03,.041),(.016,.045),(.009,.046)],gold,58)
    p.turned((x,y,1.132),[(.005,0),(.005,.013),(.013,.014),(.014,.017),(.011,.021),(.002,.022)],steel,22)


def counter(p,mark,pal):
    old=bpy.data.materials
    gold,steel,iron,red,milk,wood,green=m=[old[name]for name in (
        'Study varnished brass','Study worn brushed alloy','Study ebonised steel','Study fired vermilion',
        'Study oyster stoneware','Study aged oak','Study bottle enamel')]
    paper=pal.plain('Pastry fold paper',(.738,.598,.429),.798,double=True)
    ink=pal.plain('Baker stamp ink',(.096,.042,.015),.81,double=True)
    flour=pal.plain('Dusting of flour',(.72,.654,.496),.857)
    crust=pal.plain('Rye heel',(.341,.11,.023),.587)
    m=m.copy();m[5]=crust
    scale(p,mark,-1.51,2.295,1.066,m)
    brass_bell(p,-.18,2.144,m)
    # Mechanical till. Stamped trim and individually slanted enamel keytops.
    for k in range(9):
        x=-.581+.041*(k-4)
        for j in range(3):
            y=2.13+.047*j
            z=1.185+.028*j
            p.tube([(x,y,1.158),(x,y,z)],.008,steel,10)
            p.roll((x,y,z),(0,-.52,.854),[(0,.018),(.005,.018),(.008,.016)],gold,16,True)
            p.roll((x,y,z),(0,-.52,.854),[(.008,.014),(.01,.014)],milk if j<2 else red,16,True)
            mark(str((k+1)*(10**j)),.011+j*.004,lambda u,h:(x+u,y-.006+h*.854,z+.01+h*.52),ink if j<2 else milk)
    p.box((-.58,2.22,1.319),(.382,.025,.066),green)
    mark('2   .   7   5',.192,lambda u,h:(-.58+u,2.206,1.319+h),paper)
    # Trail of printed paper and folded carry boxes on the pick-up end.
    rng=random.Random(319)
    for stack,(x,y,count)in enumerate([(.608,2.492,3),(1.086,2.503,2),(.774,2.211,1)]):
        for j in range(count):
            xx=x+rng.uniform(-.016,.016);z=1.066+.126*j
            p.box((xx,y,z+.06),(.325,.263,.119),paper)
            p.box((xx,y,z+.112),(.341,.277,.026),milk)
            for k in (-1,1):
                p.box((xx+.12*k,y,z+.063),(.01,.28,.127),red)
            mark('Marigold',.147,lambda u,h:(xx+u,y-.1322,z+.058+h),ink,True)
            p.box((xx,y-.132,z+.026),(.17,.001,.002),red)
            for sign in (-1,1):
                p.tube([(xx+.119*sign+.033*sin(a),y+.014*sin(2*a),z+.128+.016*(1-cos(a)))for a in samples(0,tau,24)],.003,red,6)
    p.box((1.702,2.402,1.088),(.823,.588,.042),wood)
    for i in range(3):
        x=1.434+.255*i
        # Scored crust ridges and uneven flour-dusted seams on rye loaves.
        def loaf(a,t):
            r=max(.001,1-t**4)**.42
            h=.072+.006*cos(34*t+2*sin(a))+.003*sin(7*a)
            s=sin(a)
            seam=max(s,0)**4*max(0,cos(12*t+2*cos(a)))**12
            return (x+.108*r*cos(a),2.398+.225*t,1.182+r*s*(h-.015*seam))
        p.sheet(samples(0,tau,46),samples(-1,1,59),loaf,(-1,0,0),crust)
        for j in range(74):
            a=rng.uniform(.407,2.65);t=rng.uniform(-.86,.86)
            xx,y,z=loaf(a,t)
            p.oval((xx,y,z),(.00186,.00378,.00154),flour,5,9)
    for i in range(190):
        x=rng.uniform(1.324,2.083)
        y=rng.uniform(2.128,2.646)
        p.oval((x,y,1.109),(.0028,.0021,.00105),flour if i%3 else crust,4,6)
    # Stack trays on an open steel stand rather than hiding the cabinet ends.
    for dx in (-1,1):
        for dy in (-1,1):
            p.turned((-2.482+.361*dx,2.39+.216*dy,1.068),[(.012,0),(.012,.632),(.017,.64)],steel,18)
    for level in range(4):
        z=1.131+.17*level
        p.box((-2.482,2.39,z),(.78,.481,.012),steel)
        for sign in (-1,1):
            p.box((-2.482,2.39+sign*.237,z+.014),(.773,.008,.026),steel)
        for i in range(6-level):
            for j in range(3):
                x=-2.79+i*.127;y=2.25+.136*j
                p.turned((x,y,z+.007),[(.033,0),(.045,.01),(.054,.032),(.048,.065),(.027,.079),(.008,.084)],crust,18)
                # A twist of cream and a single cherry on each pastry.
                p.hose([(x+cos(a)*.035*(1-a/16),y+sin(a)*.035*(1-a/16),z+.079+.0022*a)
                    for a in samples(0,15.8,38)],.0094,milk,6)
                p.oval((x,y,z+.118),(.014,.014,.013),red,7,11)
        p.box((-2.486,2.132,z),(.308,.008,.05),paper)
        mark(['MORNING BUN','CHERRY ROLL','PAIN AU LAIT','BAKERS DOZEN'][level],.218,
             lambda u,h:(-2.486+u,2.127,z+h),ink)


def build(group,export,o,pal,work):
    if group=='MainStreet':doorway(o,pal)
    if group!='ShopGoods':return
    fixture=o['silver.shop.trim']
    bars=prune(fixture,lambda m,a,b:abs((a.x+b.x)*.5-C)<.06 and b.y<.25 and b.x-a.x>1.81)
    assert bars==24,bars
    p=Shell('Terrazzo and indexed brasswork','work.inlays',.436)
    mark=typesetter(p)
    floor(p,mark,pal)
    counter(p,mark,pal)
    stockroom(p,mark,pal)
    extend(fixture,p)
    fixture['antVirtualGeometry']=True


def stockroom(p,mark,pal):
    M=bpy.data.materials
    steel=M['Study ebonised steel'];gold=M['Study varnished brass'];walnut=M['Study aged oak']
    green=M['Study bottle enamel'];milk=M['Study oyster stoneware']
    paper=pal.materials['Pastry fold paper'];ink=pal.materials['Baker stamp ink']
    copper=M['Study worn brushed alloy']
    rng=random.Random(739)
    for x in (-.742,-.42):
        for y in (2.181,2.34):
            p.turned((x,y,1.065),[(.024,0),(.025,.012)],steel,12)
    # Under-shelf corbels, expansion screws and folded brass price channels.
    for side in (-1,1):
        c=C+side*6.32/3
        for k in range(3):
            h=1.308+.452*k
            for sign in (-1,1):
                x=c+sign*.747
                p.box((x,3.243,h-.121),(.048,.027,.22),steel)
                p.box((x,3.059,h-.037),(.046,.394,.031),steel)
                p.hose([(x,3.235-.341*sin(t),h-.215+.166*(1-cos(t)))for t in samples(0,pi/2,19)],.0088,gold,8)
                p.roll((x,3.227,h-.183),(0,-1,0),[(0,.01),(.004,.008)],gold,12,True)
            p.box((c,2.844,h-.018),(1.645,.022,.024),gold)
            for i in (-2,0,2):
                p.box((c+i*.252,2.824,h),(.167,.008,.061),ink)
                p.box((c+i*.252,2.818,h),(.152,.004,.055),paper)
                mark(['85 c','1.25','65 c'][(i//2+k)%3],.071,lambda u,v:(c+i*.252+u,2.815,h+v),ink)
        # Rolled paper sleeves in tin pots at the ends, above the work surface.
        x=c+side*.575
        p.turned((x,2.507,1.0655),[(.126,0),(.13,.011),(.13,.251),(.134,.26),(.126,.264),
            (.125,.254),(.125,.017)],copper,38)
        for k in range(18):
            a=k*2.399963
            u=x+.0215*k**.5*cos(a);v=2.507+.0215*k**.5*sin(a)
            h=rng.uniform(.337,.506)
            p.roll((u,v,1.07),(.09*cos(a),.07*sin(a),1),[(0,.019),(h,.023),(h,.02),(.28,.016)],paper,14)
        # Stock in the back of the shelf, with the pastries at the front.
        for j in range(8):
            if (side<0 and j in (1,2,5)) or (side>0 and j==4):continue
            x=c+(j-3.5)*.185
            if x< -3.124 or x>2.297:continue
            h=rng.uniform(.208,.319)
            z=2.239
            p.turned((x,3.17,z),[(.071,0),(.079,.008),(.082,.02),(.082,h-.03),(.078,h-.018),(.063,h)],green,24)
            p.turned((x,3.17,z+h),[(.064,0),(.069,.007),(.068,.025),(.06,.034)],gold,24)
            p.turned((x,3.17,z+h*.312),[(.0825,0),(.0825,.095)],paper,27)
            for sign in (0,1):
                p.turned((x,3.17,z+h*.312+.012+sign*.066),[(.0838,0),(.0838,.004)],ink,27)
            mark(['RYE','FLOUR','OATS','SUGAR'][j%4],.072,lambda u,v:(x+.0835*sin(u/.083),
                3.17-.0835*cos(u/.083),z+h*.312+.047+v),ink)
        # Keyed edge of the display. Make the return beside the aisle
        # support the shelf and rear rail when seen from inside.
        for sign in (-1,1):
            x=c+.903*sign
            p.hose([(x,.225,.819),(x,.684,.819),(x,.684,2.366),(x,.212,2.366)],.0133,gold,12)
            for z in (.832,1.417,1.906):
                p.box((x,.449,z),(.028,.487,.032),steel)
                p.hose([(x,.312,z),(x,.599,z+.126),(x,.676,z+.224)],.0062,gold,10)
                for y in (.235,.657):
                    p.roll((x,y,z),(sign,0,0),[(0,.014),(.02,.014),(.024,.009)],copper,10,True)
        for k in range(5):
            x=c+(k-2)*.358
            p.box((x,.43,1.365),(.027,.421,.043),walnut)
            p.box((x,.72,1.276),(.026,.019,.169),gold)

