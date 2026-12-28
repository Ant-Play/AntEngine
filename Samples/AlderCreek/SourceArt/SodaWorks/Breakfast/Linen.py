"""Yarn, a rolled edge and bias-cut striped cotton on the rounded counter nosing."""
from math import sin,cos,exp,pi,tau
import numpy as np
from CoachSurface import samples
from Surface import packed
from TownMaterials import png,tile_noise
from Contact import normals


def twill(f):
    size=1024
    rng=np.random.default_rng(11920)
    u=np.arange(size,dtype='f')/size
    a,b=np.meshgrid(u,u)
    scale=tile_noise(size,14,21,rng)
    fibres=rng.normal(size=(size,size)).astype('f')
    warp=np.sin(tau*213*a+.15*scale)
    weft=np.sin(tau*185*b+.174*scale)
    raised=np.sin(2*pi*(61*a+92*b))
    base=np.array([.823,.81,.777],np.float32)
    dye=np.array([.459,.181,.125],np.float32)
    t=np.minimum(a,1-a)
    stripe=((t>.069)&(t<.115))|((t>.136)&(t<.144))|((t>.172)&(t<.183))
    pigment=np.where(stripe[...,None],dye,base)
    value=.974+.026*warp+.023*weft+.026*raised+.049*scale+.026*fibres
    color=value[...,None]*pigment
    rough=.755+.076*scale+.06*fibres
    orm=np.dstack((.942+.054*weft,rough,np.zeros_like(a)))
    paths=f.paths('linen')
    for path,tex in zip(paths,(color,normals(.194*(warp+weft)+.121*raised+.061*fibres),orm)):
        png(path,packed(tex))
    return f.textured('Rust stripe huckaback',paths)


def towel(p,f):
    fabric=twill(f)
    # t runs from the hanging hem to the far edge. A quarter-cylinder wraps
    # the counter nose, followed by relaxed folds on the horizontal surface.
    def fold(u,t):
        v=(u-.5)*.301
        d=t*.727-.281
        r=.032
        arc=pi*r*.5
        wave=.51+.35*cos(6*pi*u+.94*sin(2*pi*t))+.122*cos(10*pi*u+1.91*t)
        displace=.0084*wave+.0033*cos(24*u-3*t)**2+.016*exp(-((u-.368-.066*sin(7*t))/.049)**2)
        if d<0:
            x=2.486-displace+.016*(d/.281)*sin(8*u)-.046*d*d
            z=1.09+d+.012*(1-t*2.57)*sin(2*pi*u+.36)
        elif d<arc:
            a=d/r
            x=2.518-(r+displace)*cos(a)
            z=1.09+(r+displace)*sin(a)
        else:
            x=2.518+d-arc
            relax=1.-exp(-((d-arc)/.054)**2)
            wave_height=.029*exp(-((u-.492-.116*sin(7.5*t))/.081)**2)*exp(-((t-.747)/.187)**2)
            loose=.00162+.0067*wave**3+wave_height+.0027*cos(t*18+4*u)**4
            z=(1.122+displace)*(1-relax)+(1.117+loose)*relax
        y=4.514+v+.059*t+.007*sin(t*4+3*u)+.036*max(0,d)
        return x,y,z
    # Y crossed with the direction over the edge points into the counter.
    nu,nv=61,64
    first=len(p.vertices)
    for j in range(nv+1):
        for i in range(nu+1):
            p.vertices.append(fold(i/nu,j/nv))
    for j in range(nv):
        for i in range(nu):
            k=first+j*(nu+1)+i
            coords=[(i/nu,j/nv),(i/nu,(j+1)/nv),((i+1)/nu,(j+1)/nv),((i+1)/nu,j/nv)]
            p.face((k,k+nu+1,k+nu+2,k+1),fabric,True,coords)
    fabric.use_backface_culling=False
    for u in (0,1):
        p.sweep([fold(u,t)for t in samples(0,1,64)],.0013,f.bone,7)
    for t in (0,1):
        p.sweep([fold(u,t)for u in samples(0,1,61)],.0015,f.bone,7)
    for j in range(37):
        pts=[]
        for t in (0,.385,.726):
            x,y,z=fold((j+t)/37,.015)
            pts.append((x-.00057,y,z))
        p.sweep(pts,.00063,f.thread,5)
