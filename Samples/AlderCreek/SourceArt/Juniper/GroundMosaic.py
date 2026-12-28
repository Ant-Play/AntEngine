"""One non-repeating soil field for the Alder Walk home lots. Prepare in bounded rows."""
from pathlib import Path
import sys,math
import numpy as np
here=Path(__file__).resolve().parent
sys.path[:0]=[str(here),str(here.parent)]
from Habitat import Survey,ROOTS,NEW_TREES
from TownMaterials import png


def noise(x,y,size,seed):
    a=x/size;b=y/size
    i=np.floor(a);j=np.floor(b);u=a-i;v=b-j
    u*=u*(3-2*u);v*=v*(3-2*v)
    tex=np.random.default_rng(seed).uniform(-1,1,(503,503)).astype('f')
    i=i.astype('i');j=j.astype('i')
    p=tex[j%503,i%503]*(1-u)+tex[j%503,(i+1)%503]*u
    q=tex[(j+1)%503,i%503]*(1-u)+tex[(j+1)%503,(i+1)%503]*u
    return p*(1-v)+q*v


def bake(pal,survey,n=4096):
    label='cedar-duff'
    paths=[pal.cache/(label+'-7653-'+str(n)+'-'+role+'.png') for role in ('Albedo','Normal','ORM')]
    if all(path.is_file()for path in paths):return
    rng=np.random.default_rng(4825)
    rgb=np.zeros((n,n,3),np.uint8)
    orm=np.zeros_like(rgb)
    normal=np.zeros_like(rgb)
    for a in range(0,n,96):
        b=min(n,a+96)
        # Overlap one sample at both edges to make the finite differences
        # continuous between rows. Pixel coordinates follow Blender's UV origin.
        x=-17+39*((np.arange(n,dtype='f')+.5)/n)[None,:]
        y=-7+55*((np.arange(a-1,b+1,dtype='f')+.5)/n)[:,None]
        z,slope,wet,gap,mown=survey.cover(x,y)
        mulch=0.
        for u,v,d,*_ in ROOTS+NEW_TREES:
            mulch=np.maximum(mulch,np.exp(-((x-u)**2+(y-v)**2)/(.325*d)**2))
        common=noise(x,y,1.48,15)
        patch=noise(x,y,.394,11)
        lumps=noise(x,y,.119,13)
        chaff=noise(.935*x-.357*y,.357*x+.935*y,.043,12)
        scratch=noise(.39*x+.92*y,-2.4*x+1.1*y,.026,14)
        trail=np.clip((.473-gap+.046*common+.081*lumps)*2,0,1)
        moss=np.clip(.113+.772*wet+.172*common+.173*patch+.145*lumps,0,1)
        dirt=np.clip(.07+.6*mulch+trail+.27*common-.12*patch+.186*lumps+.124*chaff-.14*mown,0,1)
        gravel=np.clip((slope-.29)*1.67 +.27*trail+.156*lumps+.116*chaff,0,.9)
        light=np.array([.565,.491,.314])
        damp=np.array([.265,.362,.156])
        turf=light+(damp-light)*moss[:,:,None]
        soil=np.array([.451,.346,.236])*(1-.265*wet[:,:,None])
        surface=turf+(soil-turf)*dirt[:,:,None]
        rock=np.array([.474,.449,.38])
        chip=1-np.clip((.31-chaff-.28*lumps)*4,0,1)
        surface+=(rock-surface)*(gravel*chip)[:,:,None]
        spec=.925+.107*common+.125*patch+.161*lumps+.124*chaff+.147*scratch-.169*mulch
        surface*=spec[:,:,None]
        surface+=rng.normal(0,.018,(b-a+2,n,1)).astype('f')
        h=.49*lumps+.25*chaff+.101*scratch+.092*patch+.368*gravel*chip
        dx=(np.roll(h,1,1)-np.roll(h,-1,1))*.47
        dy=(np.roll(h,1,0)-np.roll(h,-1,0))*.354
        v=np.stack([dx,dy,np.ones_like(h)],axis=2)
        v/=np.linalg.norm(v,axis=2,keepdims=True)
        occlusion=np.clip(.903+.123*h,0,1)
        rough=np.clip(.879+.041*chaff+.063*scratch-.186*wet-.061*dirt,.43,.98)
        pack=np.stack([occlusion,rough,np.zeros_like(h)],axis=2)
        for image,section in ((rgb,surface),(normal,.5+.5*v),(orm,pack)):
            image[a:b]=np.rint(np.clip(section[1:-1],0,1)*255).astype('u1')
    for path,layer in zip(paths,(rgb,normal,orm)):png(path,layer)
    print('SOIL_MAPS',n,flush=True)


def apply(obj,pal,survey):
    bake(pal,survey)
    mat=pal.surface('Cedar soil and swept leaves','cedar-duff',7653,size=4096,virtual=True)
    mesh=obj.data
    mesh.materials[0]=mat
    for loop,uv in zip(mesh.loops,mesh.uv_layers.active.data,strict=True):
        v=mesh.vertices[loop.vertex_index].co
        uv.uv=((v.x+17)/39,(v.y+7)/55)
    mesh.update()


if __name__=='__main__':
    from TownMaterials import Palette
    work=Path(sys.argv[sys.argv.index('--')+1])
    bake(Palette(work/'block/textures/Hillside'),Survey())

