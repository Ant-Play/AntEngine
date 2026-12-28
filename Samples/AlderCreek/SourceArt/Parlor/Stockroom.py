"""Metric material sheets for a rolled-metal lunch car and its cotton café curtains."""
import numpy as np
from Surface import packed
from Contact import normals
from TownMaterials import png,tile_noise


def material(f,name,key,base,bump,rough,metal=0,ao=None,mask=False,vt=False):
    files=f.paths('parlor-'+key)
    orm=np.dstack((np.ones_like(bump) if ao is None else ao,np.broadcast_to(rough,bump.shape),
                   np.broadcast_to(metal,bump.shape)))
    for p,data in zip(files,(base,normals(bump),orm)):
        png(p,packed(data))
    m=f.palette.plain(name,(1,1,1),.55,double=mask)
    f.maps.apply(m,None,files=files,mask=mask,vt=vt)
    return m


def aluminum(f):
    n=1024
    rng=np.random.default_rng(7894)
    noise=rng.standard_normal((n,n),dtype='f')
    wipe=tile_noise(n,171,14,rng)
    tooth=tile_noise(n,799,11,rng)
    dents=tile_noise(n,29,21,rng)
    streak=np.clip((tile_noise(n,889,19,rng)-.818)*5,0,1)
    color=np.array([.801,.78,.741],np.float32)*(1-.03*streak+.024*wipe+.012*noise)[...,None]
    return material(f,'Roll formed stainless','rib',color,.061*tooth+.115*dents-.107*streak,
                    .263+.049*tooth+.037*wipe+.091*streak+.025*noise,.918)


def lacquer(f):
    n=1024
    rng=np.random.default_rng(775)
    mottle=tile_noise(n,28,23,rng)
    peel=tile_noise(n,196,188,rng)
    grain=rng.standard_normal((n,n),dtype='f')
    color=np.array([.681,.636,.542],np.float32)*(1+.021*mottle+.011*grain)[...,None]
    return material(f,'Cabin ceiling enamel','arch',color,.044*peel+.137*mottle+.0081*grain,
                    .294+.027*mottle+.011*peel,.227)


def floor(f):
    # Four 305 mm tiles across the repeating surface. Recess joints, polish travel
    # areas, retain marble chips and hairline scratches through the grout.
    n=2048
    rng=np.random.default_rng(7351)
    t=np.arange(n,dtype='f')/n
    u,v=np.meshgrid(t,t)
    x=u*4
    y=v*4
    grid=(np.floor(x)+np.floor(y))%2
    x=x%1-.5
    y=y%1-.5
    dust=rng.standard_normal((n,n),dtype='f')
    wear=tile_noise(n,25,38,rng)
    clouds=tile_noise(n,8,11,rng)
    cut=tile_noise(n,339,376,rng)
    d=.5-np.maximum(abs(x),abs(y))
    joint=np.clip((d-.005+.0022*cut)*161,0,1)
    aggregate=tile_noise(n,207,239,rng)
    chips=np.clip((np.abs(aggregate)-.48)*6,0,1)
    swirl=np.sin(875*np.hypot(u-.5,v-.5)+dust*.58)
    pigment=np.where(grid[...,None]>.5,(.357,.343,.311),(.711,.649,.54)).astype('f')
    grain=1+.041*dust+.063*clouds+.053*wear+.193*chips*aggregate
    base=pigment*grain[...,None]
    base=base*joint[...,None]+(1-joint[...,None])*np.array([.216,.191,.154],np.float32)
    height=.011*dust+.021*aggregate+.192*joint
    rough=.347+.073*wear+.06*clouds+.019*swirl+.025*dust+.217*(1-joint)+.035*chips
    return material(f,'Soda Diner terrazzo and wax','tread',base,height,rough,ao=.79+.21*joint,vt=True)


def curtain(f):
    n=1024
    rng=np.random.default_rng(1741)
    a=np.arange(n,dtype='f')/n
    u,v=np.meshgrid(a,a)
    grain=rng.standard_normal((n,n),dtype='f')
    x,y=np.sin(2*np.pi*139*u),np.sin(2*np.pi*131*v)
    cloth=np.array([.866,.801,.651],np.float32)
    red=np.array([.514,.141,.092],np.float32)
    weave=.952+.052*x+.054*y+.037*grain
    dye=((u*8%1)<.32)*.433+((v*6%1)<.36)*.412
    dye+=.11*((u*8%1)<.083)
    border=(v>.852)&(v<.884)|(v>.903)&(v<.917)
    dye=np.where(border,.95,dye)
    base=(cloth*(1-dye[...,None])+red*dye[...,None])*weave[...,None]
    # Scalloped hem stays in the same coverage test in the depth and colour passes.
    edge=.981+.017*np.cos(2*np.pi*u*9)
    alpha=np.where(v<=edge,1.,0.)
    m=material(f,'Tab top cotton','curtain',np.dstack((base,alpha)),.078*(x+y)+.014*grain,
               .81+.047*grain,mask=True)
    m['antDiffuseWrap']=.451
    m['antFabricSheen']=.173
    return m
