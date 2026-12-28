"""A small town daily, roadside fittings and evidence of the morning trade."""
import random
from math import cos, sin, pi, tau
from mathutils import Vector
import bpy
from Buildings import extend, prune
from CoachSurface import Shell, samples
from Coupe import rounded, typesetter


def paper_boxes(o,pal):
    obj=o['street.pavement.detail']
    def old(name,low,high):
        return low.z>.46 and any(abs(.5*(low.x+high.x)-x)<.21 for x in (-1.43,17.47))
    if not prune(obj, old):
        raise ValueError('Check newspaper box footprint')
    p=Shell('The Creek Standard','tmp.news',.491)
    news=typesetter(p)
    r=random.Random(291)
    enamel=pal.plain('Claret press enamel',(.294,.023,.011),.448,.276)
    metal=bpy.data.materials['Cast iron mullions']
    copper=bpy.data.materials['Aged copper coping']
    gold=bpy.data.materials['Satin gold']
    silver=pal.plain('Coin slot zinc',(.432,.413,.351),.425,.81)
    paper=pal.plain('News stock',(.639,.591,.461),.823,double=True)
    binding=pal.plain('Binding twine',(.224,.135,.055),.8)
    ink=pal.plain('Letterpress',(.023,.031,.032),.812,double=True)
    typeface=pal.plain('Printing ink',(.131,.124,.111),.876,double=True)
    cream=pal.plain('Cream vitreous lettering',(.785,.723,.589),.512,double=True)
    for idx,(x,y) in enumerate([(-1.43,-2.47),(17.47,-10.45)]):
        # Rounded folded-steel lid, lock plate, coin return and lift-up cover.
        p.box((x,y,.796),(.588,.449,.584),enamel)
        p.box((x,y,.489),(.525,.436,.044),metal)
        p.box((x,y,.061),(.553,.444,.052),metal)
        p.box((x,y,1.093),(.602,.469,.024),metal)
        p.box((x,y,1.116),(.619,.48,.032),enamel)
        for dx in (-1,1):
            for dy in (-1,1):
                p.hose([(x+.286*dx,y+.223*dy,t)for t in (.508,1.093)],.0094,copper,10)
                p.turned((x+.256*dx,y+.203*dy,.088),[(.012,0),(.012,.009)],silver,6)
            p.box((x+.294*dx,y,.811),(.007,.362,.253),paper)
            news('THE STANDARD',.309,lambda a,b:(x+.299*dx,y+dx*a,.833+b),ink)
            news('ALDER CREEK   DAILY',.272,lambda a,b:(x+.299*dx,y+dx*a,.775+b*.67),typeface)
            for j in range(7):
                p.box((x+.296*dx,y,.63-j*.012),(.008,.234,.005),metal)
        for side in (-1,1):
            def at(a,h,d):
                return (x-a*side,y+d*side,h)
            def label(text,w,h,d,mat=ink,xoff=0,script=False):
                news(text,w,lambda a,b:at(a+xoff,h+b,d),mat,script)
            p.box(at(0,.858,.229),(.532,.024,.411),metal)
            p.box(at(0,.858,.242),(.512,.016,.386),copper)
            p.box(at(-.037,.859,.252),(.405,.012,.361),ink)
            p.box(at(-.037,.863,.26),(.381,.005,.336),paper)
            # Front page has a folio, masthead, three columns, rules and a woodcut.
            label('The Standard',.324,.992,.264,ink,-.037,True)
            p.box(at(-.037,.959,.264),(.353,.002,.004),ink)
            label('HARVEST FAIR OPENS' if idx==0 else 'ORPHEUM OPENS',.31,.932,.265,ink,-.037)
            for j in range(3):
                for k in range(24):
                    if j<2 and k<12:
                        continue
                    width=r.uniform(.079,.101) if k%7 else r.uniform(.036,.067)
                    p.box(at(-.201+j*.113+width/2,.902-.00825*k,.2634),(width,.001,.0034),typeface)
            p.box(at(-.095,.856,.264),(.218,.001,.09),typeface)
            for k in range(19):
                u=-.197+.011*k
                h=.035+.012*sin(k*1.87)+.018*sin(k*.52)
                p.box(at(u,.813+h/2,.265),(.011,.001,h),ink)
            p.box(at(.209,.923,.257),(.072,.027,.196),silver)
            p.box(at(.209,.966,.272),(.044,.006,.008),ink)
            p.roll(at(.209,.89,.271),(0,side,0),[(0,.021),(.016,.021),(.019,.017)],metal,18,True)
            label('25',.044,.798,.26,cream,.21)
            p.box(at(0,.618,.228),(.528,.015,.036),metal)
            label('ALDER CREEK   -   DAILY EDITION',.368,.56,.226,cream)
            for u in (-.227,-.141,.141,.227):
                p.roll(at(u,.617,.236),(0,side,0),[(0,.0048),(.005,.0048)],silver,10,True)
            p.hose([at(u,z,d) for u,z,d in ((-.143,.668,.25),(-.143,.663,.287),(-.132,.66,.296),
                  (.132,.66,.296),(.143,.663,.287),(.143,.668,.25))],.008,silver,12)
            for dx in (-1,1):
                p.roll(at(dx*.19,1.061,.242),(1,0,0),[(-.037,.007),(.037,.007)],gold,10,True)
                for u in (dx*.219,dx*.178):
                    p.roll(at(u,1.061,.242),(1,0,0),[(-.006,.009),(.006,.009)],metal,8,True)
            for j in range(39):
                # Rolled chips concentrated on the edge of the enamel.
                u=r.uniform(-.298,.298)
                p.box(at(u,1.102+r.uniform(.001,.017),.24),(r.uniform(.002,.014),.0018,.0021),r.choice((metal,copper)))
        for j in range(7):
            p.box((x-.016,y+.017,1.135+j*.004),(.377,.264,.004),paper if j%3 else typeface)
        for u in (-.122,.094):
            p.hose([(x+u,y+v,z) for v,z in ((-.118,1.132),(-.118,1.162),(-.113,1.166),(.149,1.166),
                     (.152,1.162),(.152,1.132))],.00208,binding,6)
        news('The Standard',.321,lambda a,b:(x+a-.014,y+b+.093,1.164),ink,True)
        for j in range(17):
            for i in range(3):
                p.box((x-.128+i*.111,y+.048-.0086*j,1.1637),(.095,.004,.0007),typeface)
    extend(obj,p)



def hardware(items,pal):
    m=bpy.data.materials
    brass=m['Satin gold']
    zinc=m['Blackened lamp castings']
    amber=m['Fire hydrant oxide red']
    gray=m['Cast iron mullions']
    aged=m['Aged copper coping']
    silver=pal.plain('Coin slot zinc',(.432,.413,.351),.425,.81)
    ivory=pal.plain('Vitreous meter type',(.7,.659,.541),.47,double=True)
    ink=pal.plain('Meter ink',(.014,.019,.017),.591,double=True)
    p=Shell('Castings','tmp.metals',.27)
    mark=typesetter(p)
    for j,x in enumerate((-21.4,-15.16,-3.82,3.14,11.35,16.21,22.09,26.1,31.18)):
        y=-2.593 if j%3 else -10.306
        for k in range(4):
            a=k*pi/2+.62
            p.turned((x+.091*cos(a),y+.091*sin(a),.054),[(.012,0),(.011,.009)],aged,6)
        p.roll((x,y-.114,1.235),(0,-1,0),[(-.014,.077),(.001,.078),(.003,.081),(.001,.086),(-.014,.088)],silver,32)
        p.roll((x,y+.098,1.212),(0,1,0),[(-.014,.072),(.005,.069),(.009,.065)],gray,24,True)
        p.roll((x,y+.102,1.212),(0,1,0),[(.004,.048),(.009,.049)],brass,24,True)
        p.box((x,y-.113,1.201),(.119,.006,.026),zinc)
        mark('MINUTES',.075,lambda a,b:(x+a,y-.117,1.201+b),ivory)
        for k in range(3):
            tick=pi*(.21+.29*k)
            mark(str(15*k),.0134,lambda a,b:(x+a+.039*cos(tick),y-.1121,1.235+b+.039*sin(tick)),ink)
        p.box((x,y-.122,1.119),(.053,.004,.008),ink)
        p.hose([(x-.032,y-.106,1.104),(x-.029,y-.128,1.092),
                (x+.029,y-.128,1.092),(x+.032,y-.106,1.104)],.0055,silver,8)
        for z in (.511,.63):
            p.turned((x,y,z),[(.039,0),(.039,.008),(.038,.01)],aged,20)
        p.box((x,y-.041,.571),(.045,.011,.106),ivory)
        mark('P',.023,lambda a,b:(x+a,y-.047,.594+b),ink)
        mark('4'+str(27+j),.033,lambda a,b:(x+a,y-.047,.547+b),ink)
    extend(items['street.fittings'],p)
    wires=Shell('Transformer detail','tmp.plant',.77)
    cable=m['Suspended line jacket']
    for x in (-26.7,-15.61,-4.1,8.17,21.64,34.1,45.5):
        y=9.41
        for z in (5.433,5.848,6.029):
            wires.turned((x,y-.26,z),[(.204,0),(.215,.011),(.215,.026),(.201,.041)],silver,24)
        for side in (-1,1):
            u=x+.118*side
            wires.turned((u,y-.271,6.066),[(.03,0),(.028,.089),(.017,.122)],ivory,12)
            for k in range(4):
                wires.turned((u,y-.271,6.075+k*.022),[(.035,0),(.038,.008),(.019,.014)],ivory,12)
            wires.hose([(u,y-.27,6.178),(u,y-.404,6.279),(x+.174*side,y-.518,6.81),
                        (x,y-.87,7.184)],.009,cable,6)
            wires.hose([(x,y-.88,7.177),(x+.407*side,y-.931,7.012),(x+.631*side,y-.902,7.094),
                        (x+.67*side,y-.88,7.111)],.009,cable,6)
        wires.box((x,y-.119,2.235),(.174,.022,.211),zinc)
        wires.box((x,y-.135,2.243),(.131,.015,.081),amber)
        for k in range(7):
            z=2.149+k*.471
            wires.turned((x,y,z),[(.142,0),(.143,.038)],gray,16)
    extend(items['street.utility'],wires)


def benches(items,pal):
    iron=bpy.data.materials['Public bench cast ends']
    brass=bpy.data.materials['Street lamp rim bronze']
    silver=pal.plain('Carriage bolts',(.284,.248,.203),.522,.652)
    for k,x,y in (('00',-2.85,-1.68),('01',4.29,-2.09)):
        p=Shell('Bench assembly','tmp.fixed',.341)
        for s in (-1,1):
            u=x+.66*s
            p.box((u,y,.432),(.061,.56,.049),iron)
            for d in (-.18,.19):
                p.box((u,y+d,.043),(.146,.142,.039),iron)
                for j in (-1,1):
                    p.turned((u+.052*j,y+d,.062),[(.013,0),(.013,.013)],silver,6)
            for j in range(6):
                p.turned((u,y+(j-2.5)*.079,.504),[(.009,0),(.008,.006)],silver,10)
            for j in range(4):
                p.roll((u,y+.263+j*.012,.662+j*.086),(0,-1,0),[(-.001,.009),(.004,.008)],silver,10,True)
            for sign in (-1,1):
                p.hose([(u,y+.212*sign*t,.43-.186*sin(t*pi*.51)) for t in samples(0,1,12)],.011,iron,8)
        p.box((x,y+.279,.92),(.337,.009,.047),brass)
        for j in (-1,1):
            p.roll((x+.148*j,y+.274,.919),(0,-1,0),[(-.003,.006),(.003,.006)],silver,9,True)
        extend(items['district.street.bench.'+k],p)


def build(group,export,o,pal,maps):
    if group=='MainStreet':
        paper_boxes(o,pal)
        hardware(o,pal)
    if group=='PublicRealm':
        benches(o,pal)
