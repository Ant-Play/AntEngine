"""Street-facing garden walls, shaded window reveals and planter stock."""
from math import sin,cos,tau,pi
from mathutils import Vector
import random
from Buildings import extend,prune
from CoachSurface import Shell,samples
from Trade import preserve_edge_finish

UP=Vector((0,0,1))


def rosette(p,base,size,shades,bloom,rng):
    for i in range(32):
        a=2.399963*i
        u=Vector((cos(a),sin(a),0)); v=u.cross(UP)
        reach=(.945-.61*i/32)*size*rng.uniform(.856,1.12)
        tw=rng.uniform(-.26,.26)
        lift=(.396+.81*i/32)*size
        def petal(t,s):
            d=.339*reach*s*sin(pi*t)**.576
            return (base+u*(reach*t)+v*(tw*t*t*reach+d)+UP*(lift*t+.127*reach*sin(pi*t)+
                .167*abs(d)-.183*reach*t**6))
        p.sheet(samples(0,1,7),[-1,0,1],petal,(0,0,1),rng.choice(shades))
    stalk=base+UP*(1.093*size)
    tip=base+Vector((.047,.058,size*1.72))
    p.hose([base,stalk,tip],.0035,shades[0],6)
    for j in range(4):
        a=2.4*j
        point=tip+Vector((.038*cos(a),.038*sin(a),-.012*j))
        p.hose([stalk,point],.0021,shades[1],4)
        for k in range(7):
            q=tau*k/7
            p.oval(point+Vector((.008*cos(q),.008*sin(q),.008)),(.0055,.0055,.011),bloom,5,8)


def beds(obj,pal):
    anchors=[]
    def occupied(m,lo,hi):
        if m.endswith('garden rosemary leaves'):
            anchors.append((lo+hi)*.5)
            return True
        return False
    cut=prune(obj,occupied)
    if not cut or len(anchors)!=10:raise ValueError((obj.name,cut,len(anchors)))
    preserve_edge_finish(obj)
    rng=random.Random(obj['antId'])
    p=Shell('Rosemary, hens and chicks','work.planters',.461)
    leaf=[pal.plain('Blue sage '+str(i),c,.745,double=True) for i,c in enumerate(
        ((.079,.173,.053),(.114,.219,.122),(.217,.276,.074),(.107,.178,.106)))]
    bud=[pal.plain('Hillside flower '+str(i),c,.579,double=True)for i,c in enumerate(
        ((.611,.109,.028),(.827,.591,.105),(.476,.121,.278)))]
    soil=next(m for m in obj.data.materials if m.name.endswith('garden mulch'))
    for k,c in enumerate(anchors):
        z=c.z-.127
        for j in range(3):
            foot=Vector((c.x+rng.uniform(-.078,.073),c.y+(j-1)*.175,z))
            rosette(p,foot,rng.uniform(.098,.159),leaf,bud[(k//5)%3],rng)
        for l in range(38):
            x=c.x+rng.uniform(-.113,.117);y=c.y+rng.uniform(-.241,.242)
            p.oval((x,y,z+.012),(.024,.014,.008),soil,4,6)
    extend(obj,p)
    obj['antVirtualGeometry']=True


def windows(obj,pal,house):
    # The jambs and trim were already cut through the clapboards. Only the
    # flat panes and opaque pocket inside each complete sash need replacing.
    anchors=[]
    def insert(m,lo,hi):
        h=hi.z-lo.z
        if m.endswith('unlit window pocket') and h<1.685:
            anchors.append((lo,hi))
            return True
        return h>.51 and m.endswith(('blue gray reflected glass','dark glass and curtain'))
    prune(obj,insert)
    if len(anchors)<4:raise ValueError((obj.name,len(anchors)))
    preserve_edge_finish(obj)
    p=Shell('Fabric blinds, glazing and recess','work.recess',.732)
    shade=pal.plain('Interior ochre chalk',(.105,.076,.041),.841)
    dim=pal.plain('Garden room dark olive',(.033,.048,.037),.924)
    textile=pal.plain('Window cotton twill',(.539,.447,.34),.758,double=True)
    textile['antFabricSheen']=.448
    brass=pal.plain('Curtain poles',(.225,.128,.056),.513,.685)
    wood=pal.plain('House interior walnut',(.105,.06,.024),.711)
    pale=pal.plain('Off white blind slats',(.434,.389,.292),.588)
    bulb=pal.plain('Bedside rice paper',(.618,.427,.221),.562,0,(.929,.574,.224))
    dark=pal.plain('Deep sea shade',(.054,.084,.078),.86,double=True)
    glass=pal.plain('Garden storm glass',(.434,.586,.632),.289,0,double=True)
    glass['antThinGlass']=True
    shader=glass.node_tree.nodes['Principled BSDF']
    shader.inputs['Alpha'].default_value=.238
    shader.inputs['Specular IOR Level'].default_value=.252
    glass.diffuse_color=(.434,.586,.632,.238)
    rng=random.Random(obj['antId'])
    midx=(house['shellMinXY'][0]+house['shellMaxXY'][0])*.5
    midy=(house['shellMinXY'][1]+house['shellMaxXY'][1])*.5
    floor=house['floor']
    for k,(lo,hi)in enumerate(anchors):
        dx,dy,h=hi-lo
        x,y,bottom=(lo.x+hi.x)*.5,(lo.y+hi.y)*.5,lo.z
        w=max(dx,dy)
        facing=Vector((0,1 if y<midy else -1,0)) if dx>dy else Vector((1 if x<midx else -1,0,0))
        along=facing.cross(UP)
        origin=Vector((x,y,bottom))
        def at(u,v,z):return origin+along*u+facing*v+UP*z
        def box(u,v,z,width,depth,height,mat):
            p.box(at(u,v,z),(width,depth,height)if dx>dy else(depth,width,height),mat)
        box(0,.729,h/2,w+.22,.044,h+.23,dim if k%3 else shade)
        for sign in (-1,1):
            box(sign*(w*.5+.014),.36,h*.5,.034,.821,h+.062,wood)
        for hh in (-.017,h+.017):box(0,.36,hh,w+.074,.79,.039,wood)
        p.panel([at(u,-.035,z)for u,z in ((-w/2,0),(w/2,0),(w/2,h),(-w/2,h))],glass,[(0,0),(1,0),(1,1),(0,1)])
        if k%3==0:
            span=rng.uniform(.48,.97)*h
            for j in range(int(span/.048)):
                hh=h-.019-.048*j
                box(0,.082,hh,w-.014,.051,.012,pale)
                box(0,.099,hh-.009,w-.018,.039,.012,textile)
            for sign in (-1,1):
                p.hose([at(sign*w*.315,.063,z)for z in (h-span,h)],.0023,wood,4)
        else:
            p.hose([at(-w*.48,.108,h-.046),at(w*.48,.108,h-.046)],.012,brass,9)
            for sign in (-1,1):
                length=rng.uniform(.203,.429)
                def drape(t,b):
                    span=length*(1-.36*sin(pi*b)+.1*cos(4*b))
                    return at(sign*w*(.5-span*t),.105+.027*sin(8*pi*t+.812*sin(pi*b)),
                        .036+(h-.089)*b+.013*sin(12*t)*((1-b)**3))
                p.sheet(samples(0,1,33),samples(0,1,9),drape,-facing,textile if k%5 else dark)
                for i in range(7):
                    p.hose([at(sign*w*(.5-length*(i+.5)/7),.108+.015*cos(q),h-.048+.017*sin(q))
                        for q in samples(0,tau,11)],.0023,brass,4)
        box(0,.518,.198,w*.789,.319,.39,wood)
        box(0,.518,.405,w*.823,.342,.032,shade)
        if k%2:
            p.turned(at(-.198*w,.513,.423),[(.062,0),(.079,.019),(.027,.042),(.017,.256)],brass,17)
            p.turned(at(-.198*w,.513,.64),[(.134,0),(.134,.009),(.099,.206),(.088,.21)],bulb,32)
        for i in range(4):
            box(.171*w+i*.042,.524,.521,.039,.142,.186+rng.uniform(-.03,.014),[dim,pale,shade,brass][i])
    extend(obj,p)
    print('GARDEN_ROOMS',obj['antId'],len(anchors),flush=True)


def dress(o,pal,survey):
    for key,house in zip(('fern','lark','copper','lookout'),survey.layout['homes']):
        prefix='district.homes.'+key
        if prefix+'.garden' in o:beds(o[prefix+'.garden'],pal)
        windows(o[prefix+'.insets'],pal,house)

