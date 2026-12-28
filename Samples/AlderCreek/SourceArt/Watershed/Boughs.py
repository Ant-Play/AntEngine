"""Generate mip-safe foliage charts in Blender from Alder Creek's existing source library."""
from math import sin,cos,pi,hypot
from random import Random
from pathlib import Path
import hashlib
import numpy as np
from Surface import image_pixels,packed,SOURCES
from TownMaterials import png,tile_noise

class Spray:
    def __init__(self,size,clear):
        self.n=size
        self.c=np.empty((size,size,4),dtype=np.float32)
        self.c[:]=[*clear,0]
        self.normal=np.zeros((size,size,3),np.float32)
        self.normal[:,:,2]=1.
        self.orm=np.empty_like(self.normal)
        self.orm[:]=[1,.83,0]

    def region(self,a,b,r):
        d=np.array(b)-a
        l=hypot(*d)
        x,y=np.asarray(a)*self.n
        w=int(self.n*r)+3
        ys=slice(max(0,int(min(y,b[1]*self.n))-w),min(self.n,int(max(y,b[1]*self.n))+w))
        xs=slice(max(0,int(min(x,b[0]*self.n))-w),min(self.n,int(max(x,b[0]*self.n))+w))
        u=(np.arange(xs.start,xs.stop,dtype='f')[None,:]-x)/self.n
        v=(np.arange(ys.start,ys.stop,dtype='f')[:,None]-y)/self.n
        s,c=d/l
        return (ys,xs),(u*s+v*c)/l,u*c-v*s,s,c

    def stamp(self,index,color,alpha,normal,rough,ao):
        base=self.c[index]
        weight=alpha[:,:,None]
        base[:,:,:3]+=weight*(color-base[:,:,:3])
        base[:,:,3]+=alpha*(1.-base[:,:,3])
        n=self.normal[index]
        n+=weight*(normal-n)
        orm=self.orm[index]
        orm[:,:,0]+=alpha*(ao-orm[:,:,0])
        orm[:,:,1]+=alpha*(rough-orm[:,:,1])

    def stem(self,a,b,r):
        index,t,d,s,c=self.region(a,b,r)
        edge=np.abs(d)
        alpha=np.clip((r*(1.-.57*t)-edge)*self.n+.5,0,1)*((t>=0)&(t<=1))
        tone=(.69+.31*np.cos(d/r*1.8))[:,:,None]
        self.stamp(index,tone*[.37,.253,.138],alpha,(0,0,1),.836,.89)

    def save(self,dest,key):
        paths=[dest/(key+'-'+k+'.png')for k in ('color','normal','orm')]
        self.c[[0,-1],:,3]=0; self.c[:,[0,-1],3]=0
        n=self.normal/np.maximum(1e-5,np.linalg.norm(self.normal,axis=2,keepdims=True))
        for p,im in zip(paths,[self.c,.5+.5*n,self.orm]):png(p,packed(im))
        print(key,'coverage',round(float(np.mean(self.c[:,:,3]>.43)),4),flush=True)
        return paths

def fir(cache,source):
    def load(role):
        item=SOURCES['pine_tree_01']['files']['twig_'+role]
        p=source/item['file']
        if hashlib.sha256(p.read_bytes()).hexdigest()!=item['sha256']:raise ValueError(p)
        return image_pixels(p)
    albedo=load('diff')
    alpha=load('alpha')[:,:,0]
    normal=load('nor_gl')*2.-1.
    orm=load('arm')
    twig=Spray(1024,[.22,.303,.134])
    rng=Random(769)
    def shoot(a,b,w,phase,value):
        region,t,d,s,c=twig.region(a,b,w)
        # The bottom of the shoot and upper needles share one tangent frame.
        u=(d+phase*np.sin(t*pi)*.012)/w
        q=np.clip(.126+.099*u,.026,.227)
        x=np.minimum((q*1024).astype(int),1023)
        y=np.clip(((.554+.433*t)*1024).astype(int),0,1023)
        samples=normal[y,x]
        nx=samples[:,:,0]*.71+u*.184+phase*.186
        ny=samples[:,:,1]*.71+.112
        oriented=np.stack((c*nx+s*ny,-s*nx+c*ny,.91+.07*samples[:,:,2]),axis=-1)
        # Exclude opaque neighbouring atlas islands around the foot and crown.
        inside=(t>=.002)&(t<=.963)&(np.abs(u)<.996)
        inside&=(t>.256)|(np.abs(u)<.30+t*.98)
        inside&=(t<.868)|(np.abs(u)<.29+(1-t)*2.63)
        density=alpha[y,x]*inside
        color=albedo[y,x]*(.844+.204*t)[:,:,None]*[.93,1.188,.924]*value
        twig.stamp(region,color,density,oriented,np.clip(orm[y,x,1],.54,.965),.627+.373*orm[y,x,0])
    def spine(t):return (.5+.027*sin(pi*t),t)
    for i in range(15):
        twig.stem(spine(i*.061),spine((i+1)*.061),.0124-.0091*i/15)
    # Split each lateral into small fans. Gaps between fans survive the first mip reductions.
    for row in range(13):
        for side in [-1,1]:
            t=.042+row*.061+(.018 if side<0 else 0)+rng.uniform(-.009,.009)
            a=spine(t)
            span=rng.uniform(.337,.436)*(1-t**1.79)
            b=(a[0]+side*span,min(.936,t+rng.uniform(.129,.227)))
            twig.stem(a,b,.0053)
            gain=rng.uniform(.796,1.032)+t*.12
            for j in range(5):
                f=.016+j*.16
                u=(a[0]+side*span*f,t+(b[1]-t)*f)
                length=(.144+.039*rng.random())*(1-.31*t)
                rot=.47+(-1 if j%2 else 1)*rng.uniform(.346,.817)
                tip=(u[0]+side*length*cos(rot),u[1]+length*sin(rot))
                shoot(u,tip,.308*length,side*float(j%2-.5),gain*rng.uniform(.899,1.103))
            shoot((a[0]+side*.49*span,t+.49*(b[1]-t)),b,.058*(1.-.3*t),side*.39,gain)
    for j in range(7):
        angle=(j-3)*.367
        end=(.507+.136*sin(angle),.803+.183*cos(angle))
        shoot(spine(.71+.013*j),end,.047,angle,1.056)
    return twig.save(cache,'silver-fir')

def alder(cache):
    chart=Spray(1024,[.287,.418,.137])
    rng=Random(7725)
    def leaf(a,b,r,tone,twist):
        region,t,d,s,c=chart.region(a,b,r*1.26)
        t=np.clip(t,-.1,1.1)
        u=t.clip(0.,1.)
        v=d/r+twist*.16*np.sin(2*pi*u)
        w=np.abs(v)
        serration=1+.048*np.sin(111*u+.41*np.sign(v))
        outer=np.sin(pi*u**1.179).clip(0,1)**.719*serration
        alpha=((outer-w)*r*chart.n+.5).clip(0,1)*((t>0)&(t<1))
        veins=np.maximum(0,np.cos((t-.151*w-.025*w*w)*pi*15.))**8
        ribs=np.exp(-w*31.)+.286*veins*np.exp(-w*1.83)
        tint=.863+.155*u+.07*v+.185*ribs+.037*np.sin(36*t+4*v)
        across=np.tanh(v*11)*.385+.079*np.sin(49*t)+twist*.336+.12*v
        along=.254*(2*t-1.)+.068*veins
        n=np.stack((across*c+along*s,-across*s+along*c,np.full_like(v,.909)),axis=-1)
        chart.stamp(region,tone*tint[:,:,None],alpha,n,.67+.097*u-.112*ribs,.866+.134*u)
    for j in range(18):
        def stem(t):return .5+.045*sin(pi*t),t
        chart.stem(stem(j*.048),stem((j+1)*.048),.0086-j*.00032)
    for j in range(7):
        for side in (-1,1):
            h=.042+.111*j+(.064 if side>0 else 0.)
            a=stem(h)
            width=(1-.42*h)*rng.uniform(.314,.396)
            dy=rng.uniform(.071,.187)
            chart.stem(a,(a[0]+width*side,a[1]+dy),.00485)
            for i in range(4):
                k=.08+.206*i
                base=(a[0]+width*side*k,h+dy*k)
                angle=.42+(-1)**i*rng.uniform(.715,1.014)
                size=rng.uniform(.152,.212)*(1-.256*h)
                to=(base[0]+side*size*cos(angle),base[1]+size*sin(angle))
                tone=np.array([.328,.462,.166])*rng.uniform(.749,1.183)+h*np.array([.091,.083,.031])
                leaf(base,to,size*rng.uniform(.267,.363),tone,rng.uniform(-1,1))
            leaf((a[0]+width*.583*side,h+dy*.583),(a[0]+side*(width+.068),h+dy+.023),.052,np.array([.434,.508,.195]),.41*side)
    leaf(stem(.834),(.52,.993),.061,np.array([.493,.581,.219]),.21)
    return chart.save(cache,'creek-alder')
