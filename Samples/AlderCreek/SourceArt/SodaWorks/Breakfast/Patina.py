"""Surface wear follows the manufactured parts independently of the player camera."""
import math
import bpy
import numpy as np
from Surface import image_pixels, packed, norm
from TownMaterials import png, tile_noise
from Contact import normals


def enamel(o,f):
    mat=bpy.data.materials['Soda Porcelain seafoam']
    m=o['redbird.counter'].data
    slot=m.materials.find(mat.name)
    uv=m.uv_layers.active.data
    # Place the seam down the rear face of the casting. Blender local coordinates
    # include the machine's rotation on the counter.
    def coord(pt):
        dx,dy,h=pt.x-3.125,pt.y-5.416,pt.z-1.117
        x,y=dx*math.cos(.217)+dy*math.sin(.217),dy*math.cos(.217)-dx*math.sin(.217)
        cx=.074 if .04<h<.304 else -.016
        return (math.atan2(y,x-cx)/math.tau)%1,.018+h/.494
    for face in m.polygons:
        if face.material_index!=slot or abs(face.normal.z)>.988:
            continue
        pts=[coord(m.vertices[m.loops[i].vertex_index].co) for i in face.loop_indices]
        wrap=max(u for u,v in pts)-min(u for u,v in pts)>.5
        for i,(u,v) in zip(face.loop_indices,pts):
            uv[i].uv=(u+int(wrap and u<.5),v)
    m.update()
    n=1536
    rng=np.random.default_rng(71133)
    noise=lambda x,y:tile_noise(n,x,y,rng)
    a=np.arange(n,dtype='f')/n
    u=a[None,:]
    z=(a[:,None]-.018)*.494
    grain=rng.standard_normal((n,n),dtype='f')
    orange=noise(488,536)
    pock=noise(163,141)
    scale=noise(73,51)
    spots=noise(23,19)
    dirt=np.zeros_like(grain)
    chips=np.zeros_like(grain)
    for h,w in ((.019,.0017),(.037,.0024),(.317,.0028),(.34,.002),(.35,.0024),(.411,.0016)):
        edge=np.exp(-((z-h+.0007*pock)/w)**2)
        dirt+=edge
        chips+=edge*np.maximum(.0,.87*pock+.68*scale+.64*spots+.2*orange+.147*grain-.486)
    for ux,h,r in ((.447,.023,.006),(.392,.324,.005),(.648,.352,.004),(.579,.408,.0032),
                   (.713,.056,.0032),(.29,.197,.0018),(.753,.396,.0039),(.334,.313,.003)):
        ring=np.hypot((u-ux)*.62,z-h)
        chips+=np.clip(1.12+.63*pock+.293*grain+.71*scale-ring/r,0,1)
    # Small gaps darken the enamel around the badge, vent bank and the cup guide.
    badge=np.hypot((u-.50)*.76,z-.38)
    dirt+=.78*np.exp(-((badge-.026)/.0027)**2)
    dirt+=.66*np.exp(-((u-.5)/.127)**2)*np.exp(-((z-.143)/.091)**2)
    chips=np.clip(chips,0,1)
    worn=np.clip(1.37*chips,0,1)
    oxide=np.clip((chips-.41)*2.2,0,1)
    value=.974+.021*scale+.042*spots+.012*grain-.073*dirt
    color=value[:,:,None]*np.array([.429,.613,.573],np.float32)
    color=color*(1-worn[...,None])+worn[...,None]*np.array([.241,.203,.147],np.float32)
    color+=oxide[...,None]*np.array([.06,-.04,-.068],np.float32)
    rough=.286+.036*scale+.016*grain+.041*spots+.104*dirt+.311*chips
    orm=np.dstack((np.clip(1.-.237*dirt-.159*chips,.46,1.),np.clip(rough,.13,.81),.487*oxide))
    paths=f.paths('mixer-glaze')
    for path,data in zip(paths,(color,normals(.039*orange+.01*grain-.218*chips),orm)):
        png(path,packed(data))
    f.maps.apply(mat,None,files=paths)


def cushion(o,f):
    from Seating import CENTRES,ANGLES
    # Reuse fine relief from the original red leather. Shape the lighter worn
    # edge and the polish of the centre around the actual rounded-square top.
    index=f.sources['leather_red_02']['files']
    color,normals_in,orm=[image_pixels(f.maps.raw/index[k]['file']) for k in ('Diffuse','nor_gl','arm')]
    n=len(color)
    rng=np.random.default_rng(8314)
    a=np.arange(n,dtype='f')/n-.5
    s,t=a[None,:],a[:,None]
    grain=tile_noise(n,185,176,rng)
    broad=tile_noise(n,11,16,rng)
    fibre=rng.standard_normal((n,n),dtype='f')
    radius=(np.abs((s-.013)*.47/.198)**4.35+np.abs(t*.47/(.203*(1+.124*s)))**4.35)**(1/4.35)
    edge=np.exp(-((radius-.922+.015*grain)/.074)**2)
    weight=np.exp(-((s+.006)**2/.082+(t+.027)**2/.074))
    rub=np.clip((.67+grain+.219*broad)*edge+.407*weight+.078*fibre,0,1)
    tint=np.array([1.409,.819,1.032],np.float32)
    color*=tint
    color+=np.array([.122,.082,.05],np.float32)*rub[...,None]
    color*=np.clip(.974+.053*broad+.012*fibre,.8,1.13)[...,None]
    orm[:,:,1]=np.clip(.455+.58*(orm[:,:,1]-orm[:,:,1].mean())-.153*weight+.055*edge+.047*grain,.217,.716)
    orm[:,:,2]=0
    paths=f.paths('swivel-hide')
    for path,data in zip(paths,(color,norm(normals_in,.488),orm)):
        png(path,packed(data))
    mat=f.textured('Pressed hide',paths,vt=True)
    mesh=o['silver.counter.seams'].data
    source=mesh.materials.find('Soda Oxblood shoulder')
    target=len(mesh.materials)
    mesh.materials.append(mat)
    uv=mesh.uv_layers.active.data
    count=0
    for face in mesh.polygons:
        if face.material_index!=source or not (.741<face.center.z<.802) or face.normal.z<.2:
            continue
        i=min(range(5),key=lambda j:abs(CENTRES[j][1]-face.center.y))
        c,s=math.cos(ANGLES[i]),math.sin(ANGLES[i])
        x,y=CENTRES[i]
        face.material_index=target
        for k in face.loop_indices:
            pt=mesh.vertices[mesh.loops[k].vertex_index].co
            u,v=pt.x-x,pt.y-y
            uv[k].uv=(.5+(u*c+v*s)/.47,.5+(v*c-u*s)/.47)
        count+=1
    if count<3000:
        raise ValueError('Missing seat top')
    print('Worn seat top faces',count,flush=True)
    mesh.update()
