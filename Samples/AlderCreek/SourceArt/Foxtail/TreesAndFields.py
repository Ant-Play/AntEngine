"""Fox-tail barley, lifted alder crowns and flowering window boxes. Units are metres."""
import bpy
import random
from math import tau, pi, cos, sin
import numpy as np
from mathutils import Vector
from Buildings import extend, prune
from DistrictGeometry import bark_limb, alder_spray
from TownGeometry import Part
from TownMaterials import png
from Harvest import bed
from Foothills import grade

UP = Vector((0, 0, 1))


def radial(theta):
    return Vector((cos(theta), sin(theta), 0))


def awns(pal, dry):
    """Generate a strip of wind-bent stems with kernels, fine beards and folded blades."""
    name = 'gold' if dry else 'olive'
    mat = pal.plain('Avena ' + name, (1, 1, 1), .82, double=True)
    mat['antDiffuseWrap'] = .39
    file = pal.cache / ('avena-' + name + '.png')
    size = 768
    randoms = random.Random('Avena ' + name)
    tint = np.array((.79, .65, .393) if dry else (.488, .517, .223))
    # Match the invisible skirt to the foliage colour to avoid dark fringes at lower mips.
    rgba = np.zeros((size, size, 4), np.float32)
    rgba[:, :, :3] = .79*tint

    def stroke(a, b, width0, width1, color):
        r = int(max(width0, width1)*size) + 2
        x0, y0 = (np.asarray(a)*size).tolist()
        x1, y1 = (np.asarray(b)*size).tolist()
        left, bottom = max(0, int(min(x0, x1))-r), max(0, int(min(y0, y1))-r)
        right, top = min(size, int(max(x0, x1))+r), min(size, int(max(y0, y1))+r)
        if right <= left or top <= bottom:
            return
        patch = rgba[bottom:top, left:right]
        dx, dy = x1-x0, y1-y0
        u, v = np.arange(left, right)[None, :] - x0, np.arange(bottom, top)[:, None] - y0
        t = np.clip((dx*u+dy*v)/max(.00001, dx*dx+dy*dy), 0, 1)
        d = np.hypot(u-t*dx, v-t*dy)
        w = (width0 + (width1-width0)*t) * size
        alpha = np.clip(w+.5-d, 0, 1)
        light = .69 + .38*np.clip(1-d/np.maximum(.6, w), 0, 1)
        patch[:, :, :3] += (light[:, :, None]*color - patch[:, :, :3]) * alpha[:, :, None]
        patch[:, :, 3] = np.maximum(patch[:, :, 3], alpha)

    for i in range(87):
        grain = (i % 7 == 0)
        x = randoms.uniform(.32, .68)
        lean = randoms.uniform(-.306, .306) if not grain else randoms.uniform(-.246, .242)
        height = randoms.uniform(.568, .859) if grain else randoms.uniform(.17, .675)
        drop = .016 if grain else randoms.uniform(.03, .35)
        width = .0032 if grain else randoms.uniform(.0048, .014)
        color = tint * randoms.uniform(.74, 1.22)
        if i % 4 == 2:
            color = color * (1.21, .98, .9)
        last = x, .004
        for n in range(1, 12):
            t = n/11
            tip = x+lean*(.26*t+.74*t*t), height*t - drop*t**3
            q = .55 if grain else .98
            stroke(last, tip, width*(1-q*(n-1)/11), width*(1-q*t), color*(.47+.64*t))
            last = tip
        if grain:
            head = np.array((.919, .743, .431)) * randoms.uniform(.86, 1.14)
            for k in range(11):
                a = last[0]+lean*.032, last[1]+.0075
                b = a[0]+(-1)**k*.012+lean*.032, a[1]+.018
                stroke(last, a, .003, .003, head)
                stroke(last, b, .005, .0017, head*(.82+.08*(k % 4)))
                stroke(b, (b[0]+lean*.062+(-1)**k*.009, b[1]+.026), .0016, .0004, head)
                last = a
    rgba[[0, -1], :, 3] = rgba[:, [0, -1], 3] = 0
    png(file, np.rint(np.clip(rgba, 0, 1)*255).astype(np.uint8))
    texture = bpy.data.images.load(str(file), check_existing=False)
    texture['antId'] = 'foxtail.grass.' + name
    texture.pack()
    tree = mat.node_tree
    node = tree.nodes.new('ShaderNodeTexImage')
    node.image = texture
    bsdf = tree.nodes.get('Principled BSDF')
    tree.links.new(node.outputs['Color'], bsdf.inputs['Base Color'])
    threshold = tree.nodes.new('ShaderNodeMath')
    threshold.operation = 'GREATER_THAN'
    threshold.inputs[1].default_value = .398
    tree.links.new(node.outputs['Alpha'], threshold.inputs[0])
    tree.links.new(threshold.outputs[0], bsdf.inputs['Alpha'])
    return mat


def meadow(obj, clusters, surface, grass, stalk):
    r = random.Random(obj['antId'])
    p = Part('Summer verge', 'tmp.grass')
    positions = []
    for x, y, rx, ry, count, height in clusters:
        for j in range(count):
            angle = r.random()*tau
            scale = r.random()**.58
            xx, yy = x+rx*cos(angle)*scale, y+ry*sin(angle)*scale
            h = height * r.uniform(.71, 1.39) * (1-.39*scale)
            positions.append((xx, yy, h))
    if surface == grade:
        heights = grade(*np.array(positions).T[:2])
    else:
        heights = [surface(x, y) for x, y, _ in positions]
    for (x, y, h), z in zip(positions, heights):
        foot = Vector((x, y, float(z)-min(.069, h*.117)))
        theta = r.random()*tau
        dry = sin(x*2.2)+sin(y*3.8+x) > r.uniform(-1.25, 1)
        drift = Vector((r.uniform(.03, .26), r.uniform(-.17, .07), 0))
        for side in range(3):
            right = radial(theta+side*1.04)
            out = UP.cross(right)
            a = foot+out*r.uniform(-.12, .12)*h
            height = h*r.uniform(.76, 1.13)
            bend = (drift+out*r.uniform(-.32, .33))*height
            span = right*height*r.uniform(.37, .56)
            b, c = a+UP*height*.54+bend*.21, a+UP*height+bend
            m = grass[int(dry if r.random() < .82 else not dry)]
            p.panel([a-span, a+span, b+span, b-span], m, [(0, 0), (1, 0), (1, .54), (0, .54)])
            p.panel([b-span, b+span, c+span, c-span], m, [(0, .54), (1, .54), (1, 1), (0, 1)])
        if h < .24 or r.random() > .31:
            continue
        # Real seed heads interrupt the card edges when looking down from the stairs.
        for k in range(3):
            tip = foot+(drift*1.8+radial(theta+k*2.4)*.24+UP*r.uniform(.81, 1.28))*h
            elbow = foot.lerp(tip, .54)+UP*h*.071
            p.tube([foot, elbow, tip], .00145, stalk, 3)
            growth = (tip-elbow).normalized()
            for i in range(8):
                tang = radial(i*2.4+theta)
                root = tip+growth*(i*.006)
                p.panel([root, root+growth*.015+tang*.008, root+growth*.041+tang*.013,
                         root+growth*.012-tang*.004], stalk)
    extend(obj, p)
    print('Verge tufts', obj['antId'], len(positions), flush=True)



def alder(key, items, pal):
    tree = items[key+'.trunk']
    crown = items[key+'.leaves']
    m = crown.data.materials[0]
    m['antDiffuseWrap'] = .36
    bark = tree.data.materials[1]
    stems = Part('Alder fruiting spurs', 'tmp.spurs')
    shoots = Part('Lower leaves and seeds', 'tmp.shoots')
    r = random.Random('New growth '+key)
    # Find the distal rings on the actual five-sided twigs. New growth springs
    # from the last ring, with buds and dry fruit on the leeward side.
    leaf = [pal.plain('Alder leaf '+str(i), c, .752, double=True)
            for i, c in enumerate(((.065,.117,.016),(.13,.173,.037),(.253,.244,.043)))]
    fruit = pal.plain('Alder catkin', (.087,.051,.021), .837)
    for poly in tree.data.polygons:
        if poly.material_index != 1 or len(poly.vertices) != 5:
            continue
        v = [tree.data.vertices[i].co for i in poly.vertices]
        foot = sum(v, Vector())/len(v)
        if (v[0]-foot).length > .005 or r.random() < .174:
            continue
        d = radial(tau*r.random())
        side = UP.cross(d)
        tip = foot+d*r.uniform(.12,.343)+UP*r.uniform(-.124,.354)
        mid = foot.lerp(tip,.481)+side*r.uniform(-.075,.075)
        bark_limb(stems,[foot,mid,tip],[.0044,.0034,.0018],bark,4)
        for j in range(3):
            direction = d+UP*r.uniform(-.98,.86)+side*r.uniform(-1,1)
            alder_spray(shoots,mid.lerp(tip,r.random()),direction,r.uniform(.279,.48),
                        r.uniform(.67,.91),r.uniform(-1.45,1.45),r.uniform(-.22,.08),m)
        if r.random() < .29:
            stem = mid-UP*.053
            stems.tube([mid,stem],.0016,bark,3)
            for j in range(3):
                root = stem+radial(2.09*j)*.007
                bark_limb(stems,[stem,root-UP*.013,root-UP*.029],[.002,.007,.003],fruit,5)
        for j in range(6):
            origin = mid.lerp(tip,j*.2)
            a = (d+side*(-1)**j*r.uniform(.37, 2)).normalized()
            b = UP.cross(a)
            reach = r.uniform(.059,.117)
            end = origin+a*reach+UP*r.uniform(-.046,.021)
            center = origin.lerp(end,.6)+UP*.014
            tint = r.choice(leaf if r.random() < .15 else leaf[:2])
            for k in (-1,1):
                q = center+b*k*reach*.31-UP*.008
                shoots.panel([origin, q-a*reach*.284, q, end, center],tint)
    if stems.faces:
        extend(tree, stems)
        extend(crown, shoots)
    print('New alder growth', key, len(shoots.faces), flush=True)


def boxes(obj, pal):
    bounds = []
    def old(name, low, high):
        if low.z > 3.4 and abs(low.y+.355)<.001 and abs(high.y+.077)<.001 and abs(high.z-low.z-.042)<.001:
            bounds.append((low,high))
        return name.startswith(('Geranium ', 'Window herbs '))
    removed = prune(obj, old)
    if not removed:
        return
    if not bounds:
        raise ValueError('No soil plane for '+obj.name)
    r = random.Random(obj['antId'])
    p = Part('Trailing ivy and geraniums', 'tmp.flora')
    green = [pal.plain('Pelargonium '+str(i), c, .799, double=True) for i,c in
             enumerate(((.034,.078,.014),(.069,.154,.022),(.157,.217,.034),(.208,.246,.058)))]
    petals = [pal.plain('Petal '+str(i), c, .67, double=True) for i,c in
              enumerate(((.493,.014,.022),(.886,.064,.036),(.852,.274,.236),(.95,.766,.531)))]
    eye = pal.plain('Anther', (.728,.396,.073), .829)
    soil = pal.plain('Black loam', (.051,.024,.014), .979)
    for low, high in bounds:
        width = high.x-low.x
        p.box(((low.x+high.x)/2,-.216,high.z+.001),(width-.047,.227,.005),soil)
        color = r.choice((0,1,2))
        for i in range(round(width*11)):
            base = Vector((r.uniform(low.x+.041, high.x-.041),r.uniform(-.30,-.154), high.z))
            angle = tau*r.random()
            fall = i % 4 == 0
            if fall:
                base.y = -.31
            a = Vector((r.uniform(-.65,.65),-1,0)) if fall else radial(angle)
            bend = base+a*(.104 if fall else .043)+UP*r.uniform(.057,.115)
            top = bend+a*r.uniform(.032,.088)+UP*(r.uniform(-.287,-.136) if fall else r.uniform(.055,.206))
            p.tube([base,bend,top],.0026,green[0],4)
            for n in range(13):
                v = base.lerp(bend,n/6) if n < 6 else bend.lerp(top,(n-6)/6)
                d = radial(n*2.4+angle)
                center = v+d*.051+UP*.018
                m = r.choice(green[:2] if n < 4 else green)
                p.tube([v,center],.0016,m,3)
                radius = r.uniform(.024,.057)
                rim = [center+radial(j*tau/10)*radius*(1 if j % 2 else .81)
                       +UP*(cos(j*tau/10-angle)*.023-.011) for j in range(10)]
                start = len(p.vertices)
                p.vertices.extend([center]+rim)
                for j in range(10):
                    p.face((start,start+1+j,start+1+(j+1)%10),m,True)
            if fall or r.random() < .13:
                continue
            for n in range(9):
                v = top+radial(n*2.399)*(.012+n*.004)+UP*(.048-n*.0028)
                p.tube([top,v],.0016,green[1],3)
                m = r.choice(petals[color:color+2])
                for j in range(5):
                    d = radial(j*tau/5+angle+n*.457)
                    q = UP.cross(d)
                    end = v+d*r.uniform(.017,.025)+UP*r.uniform(.006,.018)
                    p.panel([v-q*.002,end-q*.011,end+d*.006,end+q*.011,v+q*.002],m)
                p.tube([v,v+UP*.008],.003,eye,4)
    print('Living planters',obj.name,len(bounds),len(p.faces),flush=True)
    extend(obj,p)



def build(group, export, o, pal, maps):
    if group in ('PublicRealm', 'Hillside'):
        for k in sorted(o):
            if '.alder.' in k and k.endswith('.leaves'):
                alder(k[:-7], o, pal)
    elif group == 'Harvest':
        for key in sorted(o):
            if key.startswith('harvest.garden.slope.'):
                blades(o[key],pal)
    elif group == 'MainStreet':
        for key in sorted(o):
            if key in ('street.pine-belt.17','street.pine-belt.18'):
                spruce_shoots(o[key])
            if key.endswith('.stock'):
                boxes(o[key], pal)
    elif group == 'Canopy':
        grass = [awns(pal, False), awns(pal, True)]
        stalk = pal.plain('Barley stems', (.434,.332,.132), .879, double=True)
        meadow(o['silver.trees.lane'], [
            (-4.81,14.31,2.2,.73,92,.61),(10.31,14.36,1.86,.54,78,.76),
            (-12.51,13.84,1.69,.68,76,.41),(-3.54,7.94,1.22,.44,75,.55),
            (12.66,8.87,1.23,.5,66,.484),(21.9,9.1,2.03,.38,78,.375)
        ],grade,grass,stalk)
        meadow(o['silver.garden.shrubs'], [
            (-5.32,11.351,2.61,1.08,157,.52),(-11.46,9.11,3.67,2.23,274,.67),
            (3.51,18.208,2.22,.91,144,.57),(-1.74,26.7,2.81,1.66,193,.73),
            (4.176,24.67,1.76,1.08,109,.53),(-11.127,15.78,1.728,2.912,168,.68),
            (13.411,21.415,1.67,4.03,219,.53),(13.21,12.7,1.806,3.03,167,.614),
            (4.7,6.59,2.491,.86,162,.38),(-3.97,7.81,1.709,.921,126,.516),
            (-3.012,3.86,.556,2.19,93,.29),(6.27,15.228,.78,3.387,151,.445),
            (5.818,21.809,1.31,1.709,129,.42)
        ],bed,grass,stalk)
        for g,grouping in enumerate([
            [(-26.63,7.902,3.256,3.98,271,.689),(-1.849,18.435,2.39,2.51,254,.861)],
            [(36.6,4.33,2.731,3.031,265,.756),(39.267,-16.21,2.765,3.27,262,.69)],
            [(-35,-15.61,4.98,1.97,271,.89),(-38.419,2.147,1.91,4.21,268,.678)]
        ]):
            meadow(o['silver.trees.pine.'+str(g)], grouping,grade,grass,stalk)


def spruce_shoots(tree):
    """Replace large crossing plates with sprays originating at a curved wood centreline."""
    p=Part('Sierra spruce whorls','tmp.spruce')
    rng=random.Random(tree['antId'])
    leaves=bpy.data.materials['Sierra spruce bough']
    leaves['antDiffuseWrap']=.315
    bark=bpy.data.materials['Forest bark']
    data=tree.data
    surface=[f for f in data.polygons if data.materials[f.material_index]==leaves]
    if len(surface)%2:
        raise ValueError('Incomplete conifer spray')
    for lo,hi in zip(surface[::2],surface[1::2]):
        if len(lo.vertices)!=4 or len(hi.vertices)!=4:
            raise ValueError('Expected quad foliage')
        a,b,_,_=[data.vertices[ix].co for ix in lo.vertices]
        c,d,e,f=[data.vertices[ix].co for ix in hi.vertices]
        root,elbow,tip=(a+b)*.5,(c+d)*.5,(e+f)*.5
        length=(tip-root).length
        out=(tip-root).normalized()
        side=(b-a).normalized()
        if length<.27:
            alder_spray(p,root,out,length,.73,rng.uniform(-1.2,1.2),-.08,leaves)
            continue
        bark_limb(p,[root,elbow,tip],[length*.009,length*.005,length*.0015],bark,4)
        size=min(.396,length*.43)
        for j in range(10):
            t=.039+.095*j
            foot=root.lerp(elbow,t*2) if t<.5 else elbow.lerp(tip,t*2-1)
            d=out*.72+side*((-1)**j*rng.uniform(.534,1.123))+UP*rng.uniform(-.27,.351)
            reach=size*rng.uniform(.72,1.163)*(1-t*.402)
            alder_spray(p,foot,d,reach,rng.uniform(.54,.82),rng.uniform(-1.36,1.36),-.147,leaves)
    prune(tree,lambda name,low,high:name=='Sierra spruce bough')
    extend(tree,p)
    print('Spruce branch polygons',tree['antId'],len(surface),len(p.faces),flush=True)


def blades(obj,pal):
    # Only the old disconnected triangular blades are replaced. Flowers, stalks,
    # and their authored placement/colour survive the edit.
    import bmesh
    r=random.Random(obj['antId'])
    p=Part('Bent fescue','tmp.fescue')
    shades=[pal.plain('Fescue '+str(i),c,.864,double=True) for i,c in
            enumerate(((.064,.112,.026),(.107,.143,.038),(.122,.166,.043),
                       (.223,.223,.07),(.306,.237,.064)))]
    for s in shades:
        s['antDiffuseWrap']=.19
    bm=bmesh.new()
    bm.from_mesh(obj.data)
    cut=[]
    for f in bm.faces:
        if len(f.verts)!=3 or not obj.data.materials[f.material_index].name.startswith('Creek leaf '):
            continue
        if any(len(v.link_faces)>1 for v in f.verts):
            continue
        a,b,c=sorted([v.co for v in f.verts],key=lambda v:v.z)
        if c.z-a.z<.018:
            continue
        cut.extend(f.verts)
        foot=(a+b)*.5
        reach=c-foot
        side=(a-b).normalized()
        length=reach.length
        across=(a-b)*.191
        lean=Vector((reach.x,reach.y,0))
        tip=foot+reach*.87+lean*.71+Vector((.013,.009,-.01))
        center=foot.lerp(tip,.57)+UP*(length*.193)
        m=r.choice(shades[:4] if r.random()<.86 else shades[3:])
        start=len(p.vertices)
        p.vertices.extend([foot-across,foot+across,center-across*.666,center+across*.666,tip])
        p.face((start,start+1,start+3,start+2),m,True)
        p.face((start+2,start+3,start+4),m,True)
        if r.random()>.38:
            d=radial(tau*r.random())
            w=d.cross(UP)*.00211
            p.panel([foot-w,foot+w,foot+reach*.38+d*length*.71],r.choice(shades))
    if not cut:
        raise ValueError('No grounded blades in '+obj.name)
    bmesh.ops.delete(bm,geom=cut,context='VERTS')
    bm.to_mesh(obj.data)
    bm.free()
    obj.data.update()
    extend(obj,p)
    print('Replaced triangular blades',len(cut)//3,obj['antId'],flush=True)
