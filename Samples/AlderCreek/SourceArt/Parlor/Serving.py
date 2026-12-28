"""Optical surfaces and counter service in the Redbird room."""
from math import sin,cos,pi,tau,exp
from random import Random
import bpy
import numpy as np
from Panels import Panel
from CoachSurface import samples,arc
from Buildings import extend
from Stockroom import material
from TownMaterials import tile_noise
from Coupe import typesetter


def transmission(mat,thickness,ior=1.51):
    if not mat.get('antThinGlass'):
        raise ValueError('Not a marked thin pane: '+mat.name)
    mat['antGlassThickness']=thickness
    mat['antGlassIor']=ior


def transparent(f,name,color,alpha,roughness=.13):
    m=f.palette.plain(name,color,roughness,double=True)
    m['antThinGlass']=True
    m.node_tree.nodes['Principled BSDF'].inputs['Alpha'].default_value=alpha
    m.diffuse_color=(*color,alpha)
    return m


def glass_and_food(f,o):
    M=bpy.data.materials
    for key,distance in [('Redbird pressed flint',.0068),('Study green bottle glass',.0045),
                        ('Study CashRegister_01 pane 1',.003),('Study vintage_electric_kettle pane 1',.002)]:
        transmission(M[key],distance)
    for name,strength in [('Study food_lime_01 0',.187),('Study carrot_cake 0',.131),
                          ('Study strawberry_chocolate_cake 0',.163),('Study croissant 0',.084),
                          ('Soda Black cherry syrup',.297),('Soda Cream and vanilla',.238),
                          ('Soda Strawberry crush',.229),('Soda Lime peel',.144),('Soda Albedo pith',.21)]:
        M[name]['antDiffuseWrap']=strength
    for i in range(4):
        M['Soda Lime pulp '+str(i)]['antDiffuseWrap']=.287
    for name in ('Soda Claret porcelain','Soda Demitasse','Soda Black cherry syrup'):
        s=M[name].node_tree.nodes['Principled BSDF']
        s.inputs['Coat Weight'].default_value=.316
        s.inputs['Coat Roughness'].default_value=.209
    # Relays the local UV position within the coffee disc for the travelling normal.
    mat=M['Soda Morning roast']
    mat['antSurfaceRipple']=.016
    obj=o['silver.counter.place']
    mesh=obj.data
    layer=mesh.uv_layers.active.data
    slot=mesh.materials.find(mat.name)
    centres=((2.998,4.094),(3.042,6.013))
    for face in mesh.polygons:
        if face.material_index!=slot:
            continue
        x,y=centres[face.center.y>5.]
        for j in face.loop_indices:
            pt=mesh.vertices[mesh.loops[j].vertex_index].co
            layer[j].uv=(.5+(pt.x-x)/.0804,.5+(pt.y-y)/.0804)
    mesh.update()


def espresso(p,f):
    steam=transparent(f,'Fresh steam',(.863,.809,.702),.056,.45)
    steam['antVaporDensity']=.133
    coffee=transparent(f,'Warm meniscus',(.36,.135,.046),.194,.105)
    transmission(coffee,.0028,1.333)
    coffee['antSurfaceRipple']=.012
    honey=f.plain('Fresh crema',(.349,.152,.046),.235)
    rng=Random(763)
    for j,(x,y) in enumerate(((2.998,4.094),(3.042,6.013))):
        z=1.192
        # A slightly curled ribbon curls upward at each cup. Two uneven
        # overlapping lobes avoid a single view-aligned billboard.
        for k in (0,1):
            phase=.78+1.53*j+1.4*k
            def plume(u,h):
                a=phase+.61*h
                r=(.058+.115*h)*(u-.5)
                return (x+r*cos(a)+.011*sin(5*h+phase),y+r*sin(a)+.013*cos(h*5+phase),
                        z+(.222+.043*j-.027*k)*h)
            p.sheet(samples(0,1,6),samples(0,1,12),plume,(1,0,0),steam)
        # Closed liquid-to-air interface sitting over the opaque brew.
        first=len(p.vertices)
        p.vertices.append((x,y,z+.00072))
        for a in arc(48)[:-1]:
            p.vertices.append((x+.0378*cos(a),y+.0378*sin(a),z+.00088))
        for k in range(48):
            indices=(first,first+k+1,first+(k+1)%48+1)
            p.face(indices,coffee,True,[(.5+(p.vertices[t][0]-x)/.076,.5+(p.vertices[t][1]-y)/.076)for t in indices])
        for k in range(18):
            a=rng.uniform(.4,1.96)+j*.46
            r=rng.uniform(.00028,.00094)
            p.sweep([(x+.035*cos(a)+r*cos(t),y+.035*sin(a)+r*sin(t),z+.00114)for t in arc(8)],.000113,honey,4)


def dew(p,f):
    rng=Random(2638)
    water=transparent(f,'Condensed water',(.648,.781,.797),.15,.095)
    transmission(water,.0013,1.333)
    # Scattered droplets follow the actual flute cross-section of the milkshake.
    levels=[(.038,.029),(.06,.035),(.107,.039),(.168,.046),(.182,.049)]
    for j in range(132):
        a=rng.uniform(0,tau)
        z=rng.uniform(.057,.176)
        k=next(k for k,t in enumerate(levels)if t[0]>z)
        low,hi=levels[k-1],levels[k]
        r=low[1]+(hi[1]-low[1])*(z-low[0])/(hi[0]-low[0])+.00116*cos(14*a)
        theta=a-.42
        radius=.00033+.00149*rng.random()**3
        p.oval((2.789+r*cos(theta),3.527+r*sin(theta),1.117+z),
               (radius,radius,radius*(1.07+rng.random()*.74)),water,4,7)


def touch(f):
    # The chrome fittings and food-service steel now have separate grinding
    # directions and smudged satin bands. A fingertip alters gloss more than tint.
    n=1024
    u=np.arange(n,dtype='f')/n
    x,y=np.meshgrid(u,u)
    rng=np.random.default_rng(6323)
    mat=bpy.data.materials['Soda Nickel chrome']
    pigment=np.zeros_like(x)
    for a,b,theta in ((.307,.527,.3),(.594,.266,-.388),(.713,.749,.836),(.19,.34,.51)):
        dx,dy=x-a,y-b
        q=(dx*cos(theta)+dy*sin(theta))/.032
        t=(dy*cos(theta)-dx*sin(theta))/.057
        envelope=np.exp(-1.43*(q*q+t*t))
        pigment+=envelope*(.75+.25*np.sin(71*np.hypot(q+.251*t*t,t*.786)))
    field=lambda u,v:tile_noise(n,u,v,rng)
    polish=field(14,732)
    streak=field(28,13)
    mar=np.maximum(field(5,933)-.671,0)
    noise=rng.standard_normal(x.shape,dtype='f')
    base=(1+.009*noise-.022*pigment-.065*mar)[...,None]*np.array([.862,.861,.844],np.float32)
    rough=.197+.039*polish+.032*streak+.181*pigment+.349*mar
    files=f.paths('touched-chrome')
    from Contact import normals
    from Surface import packed
    from TownMaterials import png
    for dest,data in zip(files,(base,normals(.032*polish-.18*mar),
                                 np.dstack((1.-.057*mar,rough,.97-.138*pigment)))):
        png(dest,packed(data))
    f.maps.apply(mat,None,files=files)


def pulls(p,f):
    # Individual porcelain badges identify the five syrup taps on the back wall.
    mark=typesetter(p)
    for i,label in enumerate(('CHERRY','LEMON','VANILLA','MINT','COLA')):
        y=3.71+i*.17
        p.roll((4.671,y,1.59),(-1,0,0),[(0,.027),(.01,.029),(.012,.027)],f.chrome,32,True)
        p.roll((4.659,y,1.59),(-1,0,0),[(0,.024),(.002,.024)],f.bone,32,True)
        mark(label,.039,lambda a,b:(4.6564,y-a,1.59+b),f.wine)
        for z in (1.533,1.626):
            r=.041 if z<1.6 else .048
            p.sweep([(4.715+r*cos(a),y+r*sin(a),z)for a in arc(28)],.0016,f.brass,6)


def dress(o,f):
    glass_and_food(f,o)
    touch(f)
    p=Panel('Coffee surface, cold glass, tap labels','redbird.dessert',.32)
    espresso(p,f)
    dew(p,f)
    pulls(p,f)
    extend(o['silver.counter.place'],p)
    return ['silver.counter.place','silver.counter.seams','silver.counter.coffee','silver.counter.rail',
            'silver.counter.syrup','silver.counter.cake']
