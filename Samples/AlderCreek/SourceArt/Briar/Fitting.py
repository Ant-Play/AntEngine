"""Tailored shirt dress. Close the neckline behind the hair and save the original service clearance."""
import bpy,bmesh
from Coupe import typesetter
from Uniform import textile
from math import cos,sin,tau,pi,exp
from mathutils import Vector
from Uniform import assemble,Surface,Panel,arc,samples

def tailoring(f):
    bpy.data.objects.remove(f.parts.pop('neckerchief'),do_unlink=True)
    ob=f.parts['apron-and-dress']
    ob.data.materials[3]=f.paint('Latigo leather',(.043,.017,.009),.46)
    f.gold=next(m for m in ob.data.materials if m.name.startswith('Gold badge'))
    f.gold.node_tree.nodes['Principled BSDF'].inputs['Roughness'].default_value=.284
    bow(f,ob)
    slim(f)
    pendant(f)
    shirt(f)
    accessories(f)
    haberdashery(f)
    oxford(f)

def slim(f):
    for key in ('fitted-coffeehouse-shirt',):
        ob=f.parts[key]
        for v in ob.data.vertices:
            x,y,z=v.co
            dist=abs(x)
            if dist>.199 or y>-.049 or z<1.068:continue
            front=min(1,(-y-.049)/.085)*min(1,(.199-dist)/.062)
            fullness=exp(-((z-1.211)/.074)**2)
            taper=exp(-((z-1.098)/.046)**2)
            # Redistribute the square profile into two curved darts.
            v.co.y+=front*(.007*exp(-((z-1.221)/.042)**2)-.0023*fullness*exp(-(x/.039)**2)
                     -.004*fullness*exp(-((dist-.089)/.061)**2)+.0048*taper
                     +.0026*taper*sin(137*z+19*x-.75*cos(28*x)))
        ob.data.update()

def pendant(f):
    # Fine cable chain with an articulated stone setting at the collarbone.
    skin=Surface(f.skin)
    p=Panel('Cable chain','jewelry',.079)
    emerald=f.paint('Sea glass pendant',(.013,.171,.186),.173)
    def place(q,offset):
        x=.051*q;z=1.353+.048*abs(q)**1.27
        pt=skin.front(x,z,0)
        if pt.y>-.041:pt.y=-.05
        return x,pt.y-offset,z
    p.sweep([place(t,.0018)for t in samples(-1,1,79)],.000666,f.gold,7)
    x,y,z=place(0,.0031)
    p.oval((x,y,z-.008),(.0068,.0031,.0095),f.gold,11,21)
    p.oval((x,y-.0019,z-.0085),(.005,.0031,.0076),emerald,11,21)
    assemble(f,p,'seaglass',lambda v:{'spine_03':.924,'neck_01':.076})

def shirt(f):
    # The scarf occupied the upper collar in the previous look. Re-draft
    # both lapels on the signed depth of the shaped blouse without the scarf.
    bpy.data.objects.remove(f.parts.pop('collar-and-name'),do_unlink=True)
    blouse=f.parts['fitted-coffeehouse-shirt']
    face=Surface(blouse)
    body=Surface(f.skin)
    old=blouse.data.materials[0]
    cotton=textile(f,'bottle-green',(.057,.264,.248),246,.632)
    cotton['antFabricSheen']=.15
    for obj in f.export.all_objects:
        if obj.type!='MESH':continue
        for i,m in enumerate(obj.data.materials):
            if m==old:obj.data.materials[i]=cotton
    apron=f.parts['apron-and-dress']
    lining=apron.data.materials[2]
    edge=apron.data.materials[1]
    garnet=f.paint('Fired badge enamel',(.242,.016,.012),.302)
    thread=f.paint('Cream hand stitch',(.549,.428,.31),.748)
    p=Panel('Facing','collar',.241)
    def depth(x,z):
        # A narrow gap can occur on either side of the old sewn fronts.
        def lookup(s,u):
            try:
                q=s.front(u,z,0)
                if q.y<-.017:return q.y
            except ValueError:pass
            return 0.
        y=lookup(face,x)
        if y<-.03:return y
        yy=lookup(body,x)
        return min(yy-.005,lookup(face,x+.004),lookup(face,x-.004),-.041)
    def at(x,z,extra=.0036):
        return x,depth(x,z)-extra,z
    # Tailored central placket bridges the open neckline without clipping.
    def placket(u,v):
        x=.0125*u
        z=1.049+v*(.234+.0041*(1-u*u))
        y=depth(x,z)
        if z>1.147:y=min(y,-.169+1.09*(z-1.178)**2)
        return x,y-.002-.0027*(1-u*u),z
    p.sheet(samples(-1,1,9),samples(0,1,47),placket,(0,-1,0),cotton)
    for s in (-1,1):
        p.sweep([placket(s*.93,t) for t in samples(.034,1,41)],.001,edge,7)
        def lapel(t,v):
            x=s*(.044+.036*sin(pi*t*.854)+.036*v*(1-.35*t))*(1-.836*t**2)
            z=1.402-.134*t-.013*v-.013*sin(t*pi)
            # At the centre the lapels turn under the placket.
            x*=1-.931*t**6
            point=at(x,z,.0037+.0018*sin(v*pi)+.0021*t)
            if t<.49:
                # Ease the collar over the existing shoulder fold.
                x0,y0,z0=point
                y0=min(y0,-.073-(1.392-z0)*.898+.16*(abs(x0)-.054))
                point=x0,y0,z0
            if t>.744:
                x1,y1,z1=point
                u=min(1,(t-.744)/.212)
                u=u*u*(3-2*u)
                return x1,y1*(1-u)+min(y1,-.173+.731*x1*x1)*u,z1
            return point
        p.sheet(samples(0,1,41),samples(0,1,9),lapel,(0,-1,0),lining,(1.2,.3))
        for a,r in ((.034,.00106),(.983,.00167)):
            p.sweep([lapel(t,a)for t in samples(0,1,43)],r,edge,7)
        for i in range(28):
            path=[lapel((i+t)/28,.8) for t in (.11,.45,.77)]
            p.sweep(path,.000436,thread,5)
        p.sweep([at(s*(.092-.034*t+.011*sin(pi*t)),1.251-.195*t,.00074)for t in samples(0,1,31)],
                .00085,edge,6)
    for i in range(5):
        x,y,z=placket(0,.897-.203*i)
        y-=.013 if i==0 else .001
        p.roll((x,y,z),(0,-1,0),[(0,.0068),(.0016,.0074),(.0021,.0071)],f.gold,32,True)
        p.roll((x,y-.002,z),(0,-1,0),[(0,.0066),(.0018,.0055)],lining,28,True)
        for x1 in (-.0015,.0015):p.roll((x1,y-.0039,z),(0,-1,0),[(0,.0008),(.00039,.00067)],edge,9,True)
    # Rounded metal name cartouche, inlaid enamel and hand-lettered cream script.
    def badge(u,v,d):
        xx=.105+u
        z=1.265+v-.073*u
        return at(xx,z,d)
    for h,w,d,m in ((.014,.037,.007,f.gold),(.0124,.0355,.0081,garnet)):
        p.sheet(samples(-1,1,24),samples(-1,1,9),
            lambda x,y:badge(w*x,h*y*(1-.239*x**10),d),(0,-1,0),m)
    typesetter(p)('Nora',.04,lambda u,v:badge(u,v,.00953),lining,True)
    assemble(f,p,'embroidered-facing',lambda pt:face.weights_at(pt))
    # Tuck only the white piping and the free upper apron under the
    # leather waistband. Other disconnected pieces have separate functions.
    m=bmesh.new();m.from_mesh(apron.data)
    for face in m.faces:
        if face.material_index!=2:continue
        for vert in face.verts:
            if vert.tag:continue
            vert.tag=True
            x,y,z=vert.co
            if z>.976:
                tuck=min(1,(z-.976)/.034)**2
                vert.co.x*=1-.067*tuck
                vert.co.y+=.014*tuck
    m.to_mesh(apron.data);m.free();apron.data.update()

def accessories(f):
    # Darken the work shoe leather without losing the stamped heel pattern.
    import numpy as np
    from Complexion import put,slope
    from TownMaterials import tile_noise
    rng=np.random.default_rng(639)
    fine=tile_noise(768,192,164,rng)
    mottle=tile_noise(768,25,31,rng)
    c=(1+.138*mottle+.089*fine)[...,None]*np.array([.237,.134,.103])
    hide=put(f,'cordovan',c,slope(.086*fine),np.dstack((.97+.017*mottle,.386+.065*fine,np.zeros_like(fine))))
    f.parts['leather-footwear'].data.materials[0]=hide
    # Pearl falls must touch the ear, even from a low side angle.
    drop=f.parts['pearl-drops']
    for v in drop.data.vertices:
        x,y,z=v.co
        sx=1 if x>0 else -1
        v.co=(x*.886+sx*.007,y-.0017,1.524+(z-1.524)*.825)
    drop.data.update()
    support=Surface(f.skin)
    threads=[]
    for side in (-1,1):
        pos=Vector((side*.069,-.055,1.524))
        end=support.bvh.find_nearest(pos)[0]
        threads.append(([end,end.lerp(pos,.46),pos],[.00161,.00126,.00143],0))
    f.strokes('Pearl posts',threads,[f.gold],'head',12)

def haberdashery(f):
    from Uniform import skirt_point
    apron=f.parts['apron-and-dress']
    steel=f.paint('Antique eyelet',(.184,.092,.037),.319)
    steel.node_tree.nodes['Principled BSDF'].inputs['Metallic'].default_value=.82
    leather=apron.data.materials[3]
    cotton=apron.data.materials[2]
    stitch=f.paint('Waxed thread',(.335,.168,.074),.672)
    dark=f.paint('Inside belt punch',(.014,.004,.002),.648)
    p=Panel('Waistband and monogram','haberdashery',.147)
    def strap(a,z,d=.00086):
        return skirt_point(a,z,.015+.004*(1+cos(a))+d)
    for i in range(4):
        theta=-.431-.107*i
        v=Vector(strap(theta,1.03,.0015))
        axis=Vector((sin(theta),-cos(theta),.104))
        p.roll(v,axis,[(0,.0034),(.00068,.0036),(.0011,.0028)],steel,17,True)
        p.roll(v,axis,[(.0011,.00238),(.00125,.0023)],dark,14,True)
    for a in (.473,1.361,-1.361):
        p.sheet(samples(-.073,.073,10),samples(1.002,1.06,6),
            lambda x,z:strap(a+x,z,.0037+.0012*cos(17*x)),(0,-1,0),leather)
        for off in (-.07,.07):
            p.sweep([strap(a+off,z,.0042)for z in samples(1.001,1.061,9)],.00098,steel,6)
    for z in (1.009,1.052):
        for i in range(117):
            a=.293+i*(tau-.63)/117
            p.sweep([strap(a+t,z,.001)for t in (0,.017,.033)],.000475,stitch,5)
    wrap=Surface(apron)
    def patch(u,v):
        x=.108+u;z=.793+v
        return x,wrap.front(x,z,0).y-.00154,z
    typesetter(p)('R',.031,patch,apron.data.materials[1],True)
    for i in range(24):
        x=.062+.004*i
        p.sweep([patch(x-.108+t,.0388-.0051*sin(pi*i/24))for t in (0,.0015,.0027)],.00057,stitch,5)
    assemble(f,p,'monogram-and-strap',lambda v:wrap.weights_at(v))

def oxford(f):
    # The five eyelet pairs, cap-toe welt and lace runs follow the actual shoe
    # surface; handles remain in foot or ball space like the underlying leather.
    shoe=f.parts['leather-footwear']
    skin=Surface(shoe)
    p=Panel('Laced Oxfords','lace',.111)
    thread=f.paint('Dark waxed cotton',(.026,.014,.008),.65)
    seam=f.paint('Saddle wax',(.108,.073,.039),.611)
    metal=f.paint('Brass hooks',(.417,.229,.058),.312)
    metal.node_tree.nodes['Principled BSDF'].inputs['Metallic'].default_value=.82
    for s in (-1,1):
        def top(dx,y,extra=.001):
            x=s*(.182+.006*cos((y+.081)*26)+dx)
            v=skin.bvh.ray_cast(Vector((x,y,.235)),Vector((0,0,-1)),.234)[0]
            if v is None:raise ValueError('Missing shoe upper')
            return Vector((x,y,v.z+extra))
        for side in (-1,1):
            def facing(q,t):
                return top(side*(.008+.019*q+.004*t),-.146+.05*t+.005*q,.002)
            p.sheet(samples(.0,1,6),samples(.0,1,11),facing,(0,0,1),shoe.data.materials[0])
            p.sweep([facing(.91,t)for t in samples(0,1,12)],.00096,seam,6)
            for j in range(5):
                pos=facing(.41,.089+.196*j)
                axis=(0,-.561,.835)
                p.roll(pos,axis,[(0,.00378),(.0019,.00386),(.0023,.0028)],metal,14,True)
                p.roll(pos,axis,[(.0022,.00241),(.0025,.00221)],thread,11,True)
                if j==4:continue
                path=[]
                for t in samples(0,1,8):
                    path.append(top(side*(1-2*t)*(.0158+.004*(.092+.196*(j+t))),
                        -.144+.05*(.089+.196*(j+t)),.005+(.0038+.0017*side)*sin(pi*t)))
                p.sweep(path,.00153,thread,8)
        for y in (-.156,-.161):
            p.sweep([top(x,y-4.28*x*x,.0008)for x in samples(-.041,.041,25)],.00087,seam,6)
        for j in range(24):
            t=-.041+j*.00347
            p.sweep([top(x,-.159-4.28*x*x,.0013)for x in (t,t+.001,t+.002)],.00054,thread,5)
        c=top(0,-.099,.006)
        p.oval(c,(.0067,.0048,.0038),thread,9,14)
        for sign in (-1,1):
            p.sweep([top(sign*(.002+.032*sin(pi*t)),-.098+.008*sin(t*tau),
                         .005+.006*sin(pi*t))for t in samples(0,1,24)],.00172,thread,8)
            p.sweep([top(sign*(.003+.031*t),-.098-.016*t,.005-.002*t)for t in samples(0,1,12)],
                 .0016,thread,8)
    assemble(f,p,'oxford-details',lambda v:skin.weights_at(v))

def bow(f,apron):
    # Tie the apron in cotton at the back rather than duplicating the belt
    # leather on soft fabric. Keep the loop that sits in the buckle in leather.
    mesh=bmesh.new()
    mesh.from_mesh(apron.data)
    for poly in mesh.faces:
        if poly.tag or poly.material_index!=3:continue
        faces=[poly]
        poly.tag=True
        for a in faces:
            for edge in a.edges:
                for b in edge.link_faces:
                    if b.tag:continue
                    b.tag=True
                    faces.append(b)
        verts={v for face in faces for v in face.verts}
        if min(v.co.y for v in verts)<.019 or max(v.co.z for v in verts)<.88:continue
        for face in faces:face.material_index=2
        for v in verts:
            x,y,z=v.co
            v.co.x*=.874
            v.co.z=1.031+(z-1.031)*.912+.004*sin(x*126)
            v.co.y+=.008+.0048*sin(123*x-54*z)
    mesh.to_mesh(apron.data);mesh.free()
    apron.data.update()
