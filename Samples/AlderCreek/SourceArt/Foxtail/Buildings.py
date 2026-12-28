"""Upper rooms, fixed shop fittings and service details. All positions are in metres."""
import math,random
from math import sin,cos,pi,tau
import bmesh,bpy
from mathutils import Vector
from CoachSurface import Shell, samples
from MarketRow import SHOPS


def extend(obj,p,replace=False):
    """Preserve the Blender object, transform, Ant ID, vertex attributes and modifier chain."""
    col=obj.users_collection[0]
    tmp=p.finish(col)
    if replace:
        obj.data=tmp.data
    else:
        if len(obj.data.uv_layers)!=1:raise ValueError(obj.name)
        tmp.data.uv_layers.active.name=obj.data.uv_layers.active.name
        slots={}
        for i,m in enumerate(tmp.data.materials):
            slot=obj.data.materials.find(m.name)
            if slot<0:
                slot=len(obj.data.materials)
                obj.data.materials.append(m)
            slots[i]=slot
        # Remap before insertion: the temporary mesh has its own compact slot order.
        model=bmesh.new()
        model.from_mesh(obj.data)
        start=len(model.faces)
        model.from_mesh(tmp.data)
        model.faces.ensure_lookup_table()
        if len(model.faces)!=start+len(tmp.data.polygons):raise ValueError('Missing faces')
        for i in range(start,len(model.faces)):
            face=model.faces[i]
            face.material_index=slots[face.material_index]
        model.to_mesh(obj.data);model.free()
        obj.data.update()
    bpy.data.objects.remove(tmp,do_unlink=True)


def prune(obj,accept):
    """Remove a disconnected solid as a unit. Never punch only the camera-facing polygons."""
    bm=bmesh.new();bm.from_mesh(obj.data)
    visited=set()
    dead=[]
    for v in bm.verts:
        if v in visited:continue
        verts=[v]
        visited.add(v)
        for a in verts:
            for edge in a.link_edges:
                b=edge.other_vert(a)
                if b not in visited:
                    verts.append(b);visited.add(b)
        if not v.link_faces:continue
        name=obj.data.materials[v.link_faces[0].material_index].name
        low,high=[Vector([fun(t.co[i] for t in verts) for i in range(3)]) for fun in (min,max)]
        if accept(name,low,high):dead.extend(verts)
    if dead:bmesh.ops.delete(bm,geom=dead,context='VERTS')
    bm.to_mesh(obj.data);bm.free();obj.data.update()
    return len(dead)


def fanbox(p,at,paint,steel,dark,brass):
    x,z=at
    p.box((x,-.207,z),(.714,.534,.384),paint)
    p.box((x,-.478,z),(.653,.018,.309),steel)
    p.box((x+.126,-.489,z),(.383,.012,.276),dark)
    for i in range(14):
        p.box((x+.124,-.5,z-.126+.019*i),(.386,.022,.006),steel)
    for i in range(16):
        p.box((x-.3+.013*i,-.496,z),(.006,.012,.269),dark)
    for s in (-1,1):
        p.box((x+s*.262,-.231,z-.222),(.032,.509,.046),dark)
        p.tube([(x+s*.262,-.413,z-.231),(x+s*.262,-.013,z-.585)],.014,steel,6)
        p.roll((x+s*.32,-.477,z+.123),(0,-1,0),[(0,.009),(.014,.007)],brass,10,True)
        for i in range(12):
            p.box((x+s*.361,-.112-.023*i,z),(.009,.007,.242),dark)
    p.tube([(x-.317,-.293,z-.19),(x-.337,-.221,z-.303),(x-.331,-.112,z-.397),(x-.334,-.119,z-.514)],.008,brass,7)


def awning(obj,shop,index,steel,brass):
    p=Shell('Duck awning','canvas',.66)
    main=bpy.data.materials[shop.name+' striped duck']
    light=bpy.data.materials['Unbleached sailcloth']
    width=shop.width-.62
    x0=shop.center-width*.5
    n=2*max(6,round(width/.46))
    reach=(1.044,1.013,.94,.81,1.085)[index%5]
    drop=(.49,.51,.44,.35,.502)[index%5]
    def at(u,t):
        sag=(.055+.023*sin(u*4.2+index))*sin(t*pi)
        wave=.012*cos(u*pi*n)*sin(pi*t*.95)+.01*sin(u*26+index)
        return x0+u*width,-.12-reach*t,3.12-t*drop-sag+wave
    for i in range(n):
        u0=i/n;u1=(i+1)/n
        mat=main if i%2==0 else light
        p.sheet(samples(u0,u1,7),samples(0,1,24),at,(0,-1,1),mat,(1.,2.7))
        # One piece of fabric folds over the front rail under the sewn hem.
        def fold(u,t):
            x,y,z=at(u,1)
            fringe=.133+.039*sin(u*pi*n*.5)**2
            return x,y-.012-.013*sin(pi*t)-.009*sin(3.14*n*u)*t,z-fringe*t
        p.sheet(samples(u0,u1,9),samples(0,1,6),fold,(0,-1,0),mat,(.67,.52))
        p.tube([fold(u,1) for u in samples(u0,u1,11)],.004,light,5)
        p.tube([at(u0,t) for t in samples(0,1,17)],.0026,mat,5)
    p.tube([at(u,1) for u in samples(0,1,71)],.017,steel,10)
    p.tube([at(u,.013) for u in samples(0,1,52)],.023,steel,9)
    for i in range(shop.bays+1):
        u=.005+.99*i/shop.bays
        x,y,z=at(u,1)
        p.tube([(x,-.108,2.296),(x,y*.541,2.357),(x,y,z-.012)],.017,steel,8)
        p.tube([(x,-.13,3.06),(x,y,z-.06)],.011,brass,8)
        p.box((x,-.108,2.308),(.067,.073,.124),steel)
        p.roll((x-.036,-.135,2.308),(1,0,0),[(0,.024),(.072,.024)],brass,16,True)
    extend(obj,p,True)


def upstairs(shop,index,o,pal,materials):
    M=bpy.data.materials
    stone,wood,steel,brass,zinc,lining,shadow=materials
    width,x,h=shop.width,shop.center,shop.height
    side=width*.5
    unit=width/shop.bays
    rng=random.Random(20371+index)
    prefix='street.'+shop.name
    frame=o[prefix+'.joinery'];block=o[prefix+'.store']
    wall=M['Rusticated brick'] if shop.brick else M[shop.name+' limewash']
    sash=M[shop.name+' painted millwork']
    trim=M[shop.name+' spandrel']
    depths=[(4.06,min(5.78,h-.772))]
    if h>9:depths.append((6.54,min(8.26,h-.772)))
    removed=prune(block,lambda name,a,b: abs(a.y-.14)<.002 and abs(a.z-3.05)<.002 and b.x-a.x>width-.1)
    if removed!=8:raise ValueError((shop.name,'front wall topology',removed))
    def unwanted(name,a,b):
        if a.z<3.87 or b.y>.51 or a.y<-.088:return False
        if a.x<x-side+.19 or b.x>x+side-.19:return False
        if b.y>.20:return False
        if (name.startswith('Sash reflection') or name in ('Lamplight through linen','Warm shadow reveal')):return True
        return name in (trim.name,wood.name) and b.y<.08 and b.x-a.x<unit-.31
    prune(frame,unwanted)
    b=Shell(shop.name+' inset headers','headers',1.27)
    p=Shell(shop.name+' apartment fittings','rooms',1.14)
    glass=Shell('Sash','glazing',1)
    linen=pal.plain('Upstairs flax',(.351,.299,.224),.89,double=True)
    light=pal.plain('Reading lamp',(.719,.559,.35),.624,.02,(.81,.442,.189))
    interior=pal.plain('Unlit wall',(.095,.076,.048),.863)
    dirty=pal.plain('Window frame aged enamel',(.355,.348,.295),.641,.106)
    panel=pal.plain('Upstairs rolled glass',(.058,.104,.101),.18,.019,double=True)
    panel["antThinGlass"]=True
    panel.node_tree.nodes['Principled BSDF'].inputs['Alpha'].default_value=.286
    panel.diffuse_color=(.058,.104,.101,.286)
    def course(x1,x2,z1,z2):
        if x2-x1>.004 and z2-z1>.004:b.box(((x1+x2)/2,.18,(z1+z2)/2),(x2-x1,.311,z2-z1),wall)
    left=x-side+.009
    right=x+side-.009
    first=3.05
    for k,(lo,hi) in enumerate(depths):
        if hi<=lo+.2:raise ValueError(shop.name)
        course(left,right,first,lo)
        first=hi
        center=(lo+hi)*.5
        height=hi-lo
        cursor=left
        for i in range(shop.bays):
            xx=x+unit*(i+.5-shop.bays*.5)
            ww=min(1.24,unit-.412)
            xl=xx-.5*ww;xr=xx+.5*ww
            course(cursor,xl,lo,hi)
            cursor=xr
            # Short parallax rooms, side returns and a physical inner sill.
            p.box((xx,1.716,center),(ww+.06,.062,height+.24),interior)
            for sign in (-1,1):
                p.box((xx+sign*(ww/2+.031),1.011,center),(.058,1.371,height+.169),interior)
                p.box((xx,1.04,center+sign*(height/2+.044)),(ww+.073,1.43,.088),wood)
                p.box((xx+sign*(ww/2-.021),.06,center),(.047,.208,height-.02),sash)
            p.box((xx,.214,lo+.029),(ww+.048,.467,.041),wood)
            glass.panel([(xl,.034,lo),(xr,.034,lo),(xr,.034,hi),(xl,.034,hi)],panel)
            # Adjustable blinds, lace curtains or a dark interior with a table lamp.
            choice=(index*7+i*3+k*2)%5
            if choice in (0,1):
                for sign in (-1,1):
                    def curtain(u,t):
                        width=(.119+(.052+.074*i)*(.627+.372*cos(t*tau)))
                        return xx+sign*(ww*.5-u*width),.345+.044*cos(u*32+t*1.52)+.008*sin(u*47),lo+.043+t*(height-.069)+.018*sin(u*32)*(1-t)
                    p.sheet(samples(0,1,51),samples(0,1,10),curtain,(0,-1,0),linen)
                p.box((xx,1.09,lo+.084),(.914,.42,.18),wood)
                p.turned((xx+.148,1.075,lo+.174),[(.083,0),(.092,.016),(.025,.053),(.021,.282)],brass,20)
                p.turned((xx+.148,1.075,lo+.424),[(.143,0),(.118,.204)],light if choice==0 else linen,32)
            if choice in (1,2,4):
                count=rng.randint(8,22)
                for j in range(count):
                    z=hi-.043-j*.052
                    if z<lo+.061:break
                    p.box((xx,.116,z),(ww-.061,.063,.023),wood if choice==1 else dirty)
                    p.tube([(xl+.039,.087,z-.006),(xr-.039,.087,z-.006)],.005,lining,5)
                for u in (-.44,.44):
                    p.tube([(xx+ww*u,.084,hi),(xx+ww*u,.086,hi-.052*count)],.0029,steel,5)
            if choice==3 or (shop.name=='market' and i==1 and k==0):
                fanbox(p,(xx,lo+.255),dirty,zinc,shadow,brass)
            elif choice==2:
                p.box((xx,-.263,lo+.063),(.793,.204,.106),zinc)
            for sign in (-1,1):
                for dz in (.12,height-.102):
                    p.roll((xx+sign*ww*.49,-.096,lo+dz),(0,-1,0),[(0,.012),(.009,.01)],brass,8,True)
            for level in (lo-.114,hi+.165):
                p.box((xx,-.085,level),(ww+.405,.173,.034),stone)
        course(cursor,right,lo,hi)
    course(left,right,first,h)
    extend(block,b);extend(o[prefix+'.glazing'],glass)
    awning(o[prefix+'.awning'],shop,index,steel,brass)
    return p


def utilities(shop,index,p,materials):
    stone,wood,steel,brass,zinc,lining,shadow=materials
    x,w,h,depth=shop.center,shop.width,shop.height,shop.depth
    pipe=x+w/2-.375
    for z in (4.02,h-.863,4.755):
        p.turned((pipe,-.087,z),[(.048,0),(.058,.004),(.058,.028),(.049,.032)],brass,16)
        p.box((pipe,-.018,z+.017),(.183,.063,.024),zinc)
    for s in (-1,1):
        pillar=x+s*(w*.5-.138)
        p.box((pillar,-.134,.525),(.227,.086,.043),brass)
        for j in range(9):
            z=.56+.248*j
            p.box((pillar,-.136,z),(.222,.04,.014),stone)
        p.box((pillar,-.068,2.765),(.348,.164,.062),brass)
        # Clips and an armature beneath the projecting sign.
        for z in (3.29,3.65):
            for i in range(4):
                px=x+s*(w/2-.392-i*.631)
                p.roll((px,-.093,z),(0,-1,0),[(0,.012),(.0095,.014),(.018,.01)],brass,7,True)
        if index!=2:
            p.box((pillar,-.111,2.618),(.064,.124,.152),steel)
            p.tube([(pillar,-.163,2.681),(pillar,-.313,2.658),(pillar,-.426,2.452)],.009,brass)
    # Dipped feed line, switch boxes and clips. Kept above shop head clearance.
    edge=x-w*.5+.214
    for off in (0,.036):
        p.tube([(edge+t*(w-.44),-.197,3.964-.145*sin(pi*t)+off) for t in samples(0,1,46)],.009,steel,7)
    for j in range(5):
        t=(j+.18)/4.51
        p.box((edge+t*(w-.44),-.11,3.982-.145*sin(pi*t)),(.024,.19,.066),zinc)
    if index in (0,1,3):
        px=x+w*.216
        p.box((px,1.911,h+.317),(1.119,1.28,.763),zinc)
        p.box((px,1.911,h+.709),(1.158,1.325,.061),lining)
        p.box((px,1.263,h+.304),(.913,.027,.487),shadow)
        for r in range(17):
            p.box((px,1.235,h+.09+.026*r),(.934,.026,.009),zinc)
        p.tube([(px+.343,1.91,h+.717),(px+.343,1.91,h+.937),(px+.343,2.856,h+.937),(px+.343,2.856,h+.017)],.147,zinc,16)
    if index in (0,2,4):
        px=x-w*.262
        p.tube([(px,1.01,h-.218),(px,1.01,h+1.882)],.019,zinc)
        for j in range(8):
            p.tube([(px,1.01-.34+j*.088,h+1.553),(px+1.054,1.01-.34+j*.088,h+1.872)],.0065,zinc,6)
        p.tube([(px,1.01,h+1.556),(px+1.073,1.018,h+1.876)],.014,steel)
        p.tube([(px+.57,1.009,h+1.733),(px,1.01,h+1.406),(px-.431,1.64,h+.021)],.006,steel,6)
    return p


def diner(o,pal):
    M=bpy.data.materials
    black=pal.plain('Ebonised appliance black',(.025,.023,.019),.397,.478)
    nickel=M['Polished diner chrome']
    warm=M['Buttercream porcelain']
    teal=M['Sea glass counter enamel']
    ruby=M['Cherry piping']
    silver=M['Brushed aluminum']
    light=pal.plain('Redbird neon lettering',(.79,.46,.265),.377,0,(2.035,.992,.435))
    rubyLight=pal.plain('Redbird red tube',(.517,.059,.006),.274,0,(1.316,.041,.008))
    p=Shell('Redbird porcelain sign returns','return',.611)
    for s in (-1,1):
        for j in range(8):
            x=s*(.772+j*.584)
            p.box((x,-.073,.572),(.561,.119,.808),teal)
            for z in (.209,.907):
                p.roll((x,-.124,z),(0,-1,0),[(0,.011),(.013,.011)],nickel,10,True)
        for j in range(11):
            x=s*(.835+j*.42)
            p.box((x,-.329,2.639),(.038,.038,.139),silver)
            p.roll((x,-.348,2.661),(0,-1,0),[(0,.011),(.008,.011)],nickel,8,True)
        for z in (2.549,2.596,3.268,3.349):
            p.tube([(s*.004,-.316,z),(s*5.31,-.316,z),(s*5.392,-.291,z),(s*5.487,-.205,z),(s*5.481,.083,z)],.010,black if z<2.57 else nickel,8)
        p.tube([(s*.011,-.362,3.338),(s*5.146,-.362,3.338),(s*5.32,-.361,3.338)],.009,rubyLight)
        for j in range(14):
            x=s*(.584+j*.34)
            p.roll((x,-.231,2.551),(0,0,-1),[(0,.051),(.027,.051),(.032,.04)],silver,16,True)
            p.oval((x,-.231,2.496),(.029,.029,.038),light,7,11)
    for dx in (-.197,.197):
        x=-3.5+dx
        p.tube([(x,.08,3.601),(x,-.298,4.293),(x,-.298,5.022)],.021,silver)
    for i in range(9):
        a=i/8
        x=-3.856+a*.705
        for z in (3.554,4.403):
            p.oval((x,-.539,z),(.022,.022,.022),light,6,10)
    # Ventilation flues and cast rain caps are visible over the low roof.
    for i,x in enumerate((3.92,4.45)):
        p.turned((x,1.801,3.556),[(.224,0),(.214,.145),(.155,.17),(.152,.794+i*.194),(.203,.835+i*.194),(.203,.896+i*.194),(.045,.94+i*.194)],silver,34)
        for j in range(3):
            p.turned((x,1.801,4.253+i*.194+j*.031),[(.175,.0),(.175,.011)],black,30)
    extend(o['redbird.fascia'],p)


def build(group,export,o,pal,maps):
    if group=='MainStreet':
        names=['Indiana limestone','Salvaged fir','Cast iron mullions','Aged copper coping','Weathered zinc downpipe','Store recess','Warm shadow reveal']
        materials=[bpy.data.materials[name] for name in names]
        for index,shop in enumerate(SHOPS):
            p=upstairs(shop,index,o,pal,materials)
            utilities(shop,index,p,materials)
            extend(o['street.'+shop.name+'.stock'],p)
            print('Recesses and joinery',shop.name,flush=True)
    elif group=='Redbird':
        diner(o,pal)
    elif group=='PublicRealm':
        from RoadFurniture import street
        street(o,pal,maps)
