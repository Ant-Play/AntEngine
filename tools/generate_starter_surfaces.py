"""Bake native HDR radiance and tileable PBR maps for the desktop starter projects.

Requires Python and NumPy only when reauthoring the sources. All distances are metres.
The mountain skyline is rendered from a procedural height field in cylindrical strips.
"""
from pathlib import Path
import argparse
import json
import math
import struct
import uuid

import numpy as np

PI = np.float32(math.pi)
SUN = np.array([.54, .736, .41], np.float32)
SUN /= np.linalg.norm(SUN)
RANDOM = np.random.default_rng(5649).uniform(-1, 1, (512, 512)).astype(np.float32)


def mix(a, b, t):
    return a + (b-a)*t


def fade(t):
    x = np.clip(t, 0, 1)
    return x*x*(3-2*x)


def noise(x, y, tile=512):
    i, j = np.floor(x).astype('i'), np.floor(y).astype('i')
    a, b = fade(x-i.astype('f')), fade(y-j.astype('f'))
    i0, j0 = i % tile, j % tile
    i1, j1 = (i+1) % tile, (j+1) % tile
    return mix(mix(RANDOM[j0, i0], RANDOM[j0, i1], a),
               mix(RANDOM[j1, i0], RANDOM[j1, i1], a), b)


def fractal(x, y, n, ridges=False):
    value = 0
    amplitude = .58
    for _ in range(n):
        h = noise(x,y)
        value = value+amplitude*(.40-np.abs(h) if ridges else h)
        x, y = 1.69*x-1.13*y+81, 1.13*x+1.69*y-17
        amplitude *= .535
    return value


def rgb(*values):
    return np.array(values, dtype=np.float32)


def normal(v):
    return v/np.maximum(np.linalg.norm(v,axis=-1,keepdims=True), 1e-7)


def dome(w):
    h=w//2
    lon=(np.arange(w,dtype='f')+.5)/w*2*PI-PI
    lat=PI*(.5-(np.arange(h,dtype='f')+.5)/h)[:,None]
    x,y,z=np.broadcast_arrays(np.cos(lat)*np.cos(lon), np.cos(lat)*np.sin(lon), np.sin(lat))
    dot=np.clip(x*SUN[0]+y*SUN[1]+z*SUN[2],0,1)
    # A broad forward scattering lobe. The renderer adds the real sun disc at run time.
    horizon=rgb(1.09,1.34,1.60)+dot[...,None]**7*rgb(2.6,1.43,.63)
    sky=mix(horizon, rgb(.075,.30,.79),fade(np.maximum(z,0)**.55*1.3)[...,None])
    sky+=dot[...,None]**18*rgb(.74,.44,.20)+dot[...,None]**225*rgb(6.3,4.56,2.4)
    start=slice(0,h//2)
    u=x[start]/(z[start]+.062)
    v=y[start]/(z[start]+.062)
    billows=fractal(u*.94+8, v*1.14-3, 8)
    clouds=fade((billows+.09)*3.45)*fade(z[start]*34)
    rim=fade((billows-np.roll(billows,4,0))*4+.39)
    sky[start]=mix(sky[start], (rgb(.96,1.13,1.34)+rim[...,None]*rgb(1.7,1.53,1.30))*
                   (1+1.8*dot[start,...,None]**8),clouds[...,None])
    sky[z<0]=rgb(.22,.265,.31)
    # Terrain discontinuities and erosion are evaluated in world space across the longitude seam.
    distance=np.geomspace(435,6100,1460,dtype='f')[:,None]
    cx,sy=np.cos(lon),np.sin(lon)
    a,b=distance*cx,distance*sy
    warp=fractal(a*.0011+37,b*.0011-4,4)*187
    folds=fractal((a+warp)*.0018+12.3,(b-warp)*.0016+14.8,8,True)
    summit=np.zeros_like(a)
    for angle,dist,high,radius in [(-27,3260,1070,1590),(21,2600,630,1010),
        (40,3610,1290,1510),(-3,4600,710,1390),(-85,1700,630,760),
        (120,2510,930,1200),(163,2250,1180,1290),(-149,2020,850,840),
        (-48,1310,510,780),(69,1420,570,730)]:
        t=math.radians(angle)
        d=np.hypot(a-dist*math.cos(t)+.37*warp,b-dist*math.sin(t)-.48*warp)
        summit=np.maximum(summit,high*(np.maximum(1-d/radius,0)**1.25))
    terrain=-294+distance*.067+summit+folds*(132+distance*.156)
    terrain+=fractal((a+warp)*.004,b*.005,6,True)*118
    gr=np.gradient(terrain, distance[:,0], axis=0)
    gt=(np.roll(terrain,-1,1)-np.roll(terrain,1,1))/(distance*(4*PI/w))
    n=normal(np.stack((-cx*gr+sy*gt,-sy*gr-cx*gt,np.ones_like(gr)),axis=-1))
    facing=np.clip(np.sum(n*SUN,axis=-1),0,1)
    snow=fade((terrain-365+folds*220+(n[...,2]-.59)*526)/145)
    albedo=mix(rgb(.149,.152,.174),rgb(.88,.91,.96),snow[...,None])
    stone=albedo*(rgb(.32,.50,.79)+rgb(2.4,1.9,1.44)*facing[...,None])
    mist=np.exp(-distance*.000235)*(1-.49*fade((180-terrain)/260))
    haze=rgb(.74,.948,1.18)+np.maximum(0,cx*SUN[0]+sy*SUN[1])[...,None]**7*rgb(1.35,.91,.66)
    radiance=mix(haze,stone,mist[...,None])
    rows=(h*(.5-np.arctan2(terrain,distance)/PI)).astype('i')
    cols=np.arange(w)
    last=np.full(w,h)
    for i,row in enumerate(rows):
        # Draw the nearest visible sample for every ray in the vertical strip.
        for k in range(max(0,int((last-row).max()))):
            visible=(row+k)<last
            sky[row[visible]+k,cols[visible]]=radiance[i,visible]
        last=np.minimum(last,row)
    sky=mix(sky,rgb(.21,.234,.262),fade((-z-.13)/.42)[...,None])
    return sky.reshape(h//2,2,w//2,2,3).mean((1,3))


def filter_radiance(source, level):
    """Cosine convolution at the last level, rough reflection cones for the other levels."""
    h,w=source.shape[:2]
    lon=(np.arange(w,dtype='f')+.5)/w*2*PI-PI
    lat=PI*(.5-(np.arange(h,dtype='f')+.5)/h)[:,None]
    side=np.stack((np.broadcast_to(-np.sin(lon),(h,w)),np.broadcast_to(np.cos(lon),(h,w)),
                   np.zeros((h,w),'f')),axis=-1)
    n=np.stack(np.broadcast_arrays(np.cos(lat)*np.cos(lon),np.cos(lat)*np.sin(lon),np.sin(lat)),axis=-1)
    up=np.cross(n,side)
    output=np.zeros_like(source)
    count=(0,12,28,56,128,256,512,1024)[level]
    alpha=level/6
    total=0
    for i in range(count):
        u=(i+.5)/count
        phi=i*2.39996323
        c=math.sqrt(1-u) if level==7 else max(0,2*(1-u)/(1+(alpha*alpha-1)*u)-1)
        if not c: continue
        ray=n*c+(side*math.cos(phi)+up*math.sin(phi))*math.sqrt(1-c*c)
        px=((np.arctan2(ray[...,1],ray[...,0])/(2*PI)+.5)*w).astype('i')%w
        py=np.clip((np.arccos(np.clip(ray[...,2],-1,1))/PI*h).astype('i'),0,h-1)
        weight=1 if level==7 else c
        output+=source[py,px]*weight
        total+=weight
    return output/total


def write_tex(root, name, source, kind, virtual=False):
    sky=kind==2
    levels=8 if sky else source.shape[0].bit_length()
    with (root/(name+'.anttex')).open('wb') as f:
        f.write(b'ANTTEX 2\n'+struct.pack('<II',kind,levels))
        for level in range(levels):
            h,w=source.shape[:2]
            if sky:
                image=filter_radiance(source,level) if level else source
                payload=np.ones((h,w,4),dtype='<f2')
                payload[:,:,:3]=image
            else:
                image=source**(1/2.2) if kind==1 else source
                payload=np.full((h,w,4),255,dtype='u1')
                payload[:,:,:3]=np.clip(image*255+.5,0,255).astype('u1')
            f.write(struct.pack('<III',w,h,payload.strides[0]))
            f.write(payload.tobytes())
            if level+1<levels:
                source=source.reshape(h//2,2,w//2,2,3).mean((1,3))
                if name.endswith('Normal'):source=normal(source*2-1)*.5+.5
    meta=dict(FileVersion=1,Id=str(uuid.uuid5(uuid.NAMESPACE_URL,'antengine:starter:'+name+'.anttex')),
              Type='Texture',Dependencies=[])
    if virtual:meta['Tags']={'VirtualTexture':'true'}
    (root/(name+'.antmeta')).write_text(json.dumps(meta)+'\n',encoding='utf8',newline='\n')


def stock(root, name, scale, virtual):
    res=512
    u=(np.arange(res,dtype='f')+.5)/res
    x,y=np.meshgrid(u,u)
    def f(k):
        return noise((x+.231)*k,(y+.163)*k,k)
    grain=np.random.default_rng(711).normal(0,1,x.shape).astype('f')
    layers=sum(f(2**k)*(.77**k) for k in range(1,10))
    broad=f(4)*.45+f(8)*.33+f(16)*.22
    if name=='Cast':
        # Composite concrete with aggregate pits, trowel lines and cast-in sockets.
        pits=fade((f(128)+grain*.29-.55)*3.0)
        grit=grain*.037+layers*.108-pits*.225
        value=.69+grit-.13*f(64)**2
        bump=.0023*layers-.0015*pits+.00052*grain
        rough=.68-.11*layers+.04*grain
        ring=np.hypot(np.abs(x-.5)-.438,np.abs(y-.5)-.438)
        hole=fade((.015-ring)*350)
        value*=1-.77*hole
        bump-=.006*hole
    elif name=='Tread':
        cell=np.minimum(np.abs((x+y)*32%1-.5),np.abs((x-y)*32%1-.5))
        pad=fade((cell-.035)*7)
        value=.30+.34*pad+.09*layers+.04*grain
        bump=.0015*pad+.00008*grain
        rough=.68-.18*pad+.03*grain
    else:
        lathe=noise(x*5,y*512)
        scratch=fade((noise(x*8+11,(y+.01*x)*512)-.67)*6)
        value=.72+.08*lathe+.061*layers-.16*scratch+.017*grain
        bump=.00005*lathe-.00027*scratch+.00004*grain
        rough=.47+.14*broad+.14*lathe-.08*scratch+.032*grain
    dz=lambda i:(np.roll(bump,1,i)-np.roll(bump,-1,i))*res/(2*scale)
    maps={'Color':(np.clip(value[...,None]*rgb(1,.985,.947),.04,1),1),
          'Normal':(normal(np.stack((dz(1),dz(0),np.ones_like(x)),axis=-1))*.5+.5,0),
          'Masks':(np.stack((np.clip(value*1.65,.3,1),np.clip(rough,.21,.93),np.ones_like(x)),axis=-1),0)}
    for suffix,(source,kind) in maps.items():
        write_tex(root,name+suffix,source,kind,virtual)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output',type=Path,default=Path(__file__).resolve().parents[1]/'Templates/Games/Content/Starter')
    parser.add_argument('--only',choices=['sky','stock'])
    args=parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=True)
    if args.only!='sky':
        for name,scale in [('Cast',2),('Tread',1.2),('Alloy',.75)]:
            stock(args.output,name,scale,name=='Cast')
    if args.only!='stock':write_tex(args.output,'Summit',dome(4096),2)


if __name__=='__main__':
    main()
