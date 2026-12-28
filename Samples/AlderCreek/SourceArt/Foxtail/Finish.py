"""Measured surface layers. Bake coverage, roughness and relief together in a shared chart."""
from math import cos,sin,pi,tau
import random
from pathlib import Path
import bpy,numpy as np
from CoachSurface import Shell,samples
from Surface import packed,png,tile_noise
from Buildings import extend
from RoadProfile import road_z

def sat(v):return np.clip(v,0,1)
def ramp(v):return sat(v)**2*(3-2*sat(v))
def to_linear(v):return np.where(v<.04045,v/12.92,((v+.055)/1.055)**2.4)
def to_srgb(v):return np.where(v<.0031308,12.92*v,1.055*sat(v)**(1./2.4)-.055)

class Laminate:
    def __init__(self,size,seed,span):
        self.size=size
        self.rng=np.random.default_rng(seed)
        self.u,self.v=np.meshgrid(np.arange(size,dtype='f')/size,np.arange(size,dtype='f')/size)
        self.grit=self.rng.normal(0,1,(size,size)).astype('f')
        self.height=np.zeros_like(self.u)
        self.ao=np.ones_like(self.u)
        self.rough=self.ao*.7
        self.metal=self.ao*0
        self.color=np.zeros((size,size,3),dtype='f')
        self.normal=None
        self.opacity=None
        self.span=span

    def noise(self,a,b=None):
        return tile_noise(self.size,a,b or a,self.rng).astype('f')

    def layer(self,coverage,reflectance,rough,metal=0,mm=0,occlusion=1):
        mask=sat(coverage)*np.ones_like(self.u)
        self.color+=(np.asarray(reflectance,dtype='f')-self.color)*mask[:,:,None]
        self.rough+=(rough-self.rough)*mask
        self.metal+=(metal-self.metal)*mask
        self.ao+=(occlusion-self.ao)*mask
        self.height+=mm*mask


    def maps(self,folder,stem):
        n=np.zeros_like(self.color)
        n[:,:,2]=1.
        if self.normal is not None:n=self.normal*2-1
        for i,axis in enumerate((1,0)):
            delta=(np.roll(self.height,1,axis)-np.roll(self.height,-1,axis))*.0005*self.size/self.span[i]
            n[:,:,i]+=np.clip(delta,-.85,.85)
        n/=np.maximum(.00001,np.linalg.norm(n,axis=2,keepdims=True))
        orm=np.stack((sat(self.ao),np.clip(self.rough,.06,1),sat(self.metal)),axis=2)
        color=to_srgb(self.color)
        if self.opacity is not None:color=np.dstack((color,self.opacity))
        paths=[]
        for kind,image in zip(('diffuse','normal','response'),[color,.5*n+.5,orm]):
            dest=folder/('ft-'+stem+'-'+kind+'.png')
            png(dest,packed(image));paths.append(dest)
        return paths


def coat(mat,maps,files,tint=(1,1,1),vt=False,mask=False):
    for node in list(mat.node_tree.nodes):
        if node.type not in ('OUTPUT_MATERIAL','BSDF_PRINCIPLED'):mat.node_tree.nodes.remove(node)
    maps.apply(mat,None,tint,vt,files,mask)
    return mat


def linen(maps):
    a=Laminate(512,73980,(.25,.44))
    u,v=a.u,a.v
    edge=np.minimum(u,1-u)
    thread=np.sin(2*pi*101*u)*np.sin(2*pi*90*v)
    seam=ramp((.022-edge)*102)
    dye=.816+.049*a.noise(5,4)+.044*a.noise(113,4)+.086*thread+a.grit*.058
    a.layer(1,sat(dye)[:,:,None]*[.981,.93,.838],.845-.034*thread,mm=.077*thread+.014*a.grit)
    a.layer(seam,(.46,.425,.339),.855,mm=.44)
    a.layer(ramp((.004-np.abs(edge-.011))*411)*(np.sin(v*53*tau)>-.34),(.788,.674,.555),.911,mm=.27)
    streaks=ramp((.38+a.noise(31,2)*.27+a.noise(146,9)*.08+a.grit*.034-np.sin(v*pi))/.48)
    a.layer(streaks*.42,(.246,.211,.158),.887,occlusion=.88)
    return a.maps(maps.root,'cotton')


def enamel(maps):
    a=Laminate(512,2386,(1.12,1.12))
    c,n,orm=maps.source("concrete_floor_worn_001",512)
    a.normal=n
    a.normal[:,:,:2]=(n[:,:,:2]-.5)*.087+.5
    cloud=a.noise(6);mottle=a.noise(112);runs=a.noise(223,13)
    abrasion=ramp((.67*mottle+.14*a.grit+.31*cloud-.68)*6)
    patina=ramp((.309*cloud+.311*runs+.148*a.grit-.17)*1.56)
    a.layer(1,sat(.777+.106*cloud+.073*runs+.036*a.grit)[:,:,None]*[.98,.965,.951],
            .469+.074*cloud+.055*runs,.181,mm=.072*mottle+.011*a.grit)
    a.layer(.675*abrasion,(.221,.162,.11),.715,.407,mm=-.22,occlusion=.708)
    a.layer(.582*patina,to_linear(c)*.712,.61,.09,mm=.053)
    return a.maps(maps.root,'iron')


def lane_paint(maps):
    a=Laminate(1024,4311,(1.43,1.43))
    c,n,m=maps.source('asphalt_02',1024)
    a.normal=n
    a.normal[:,:,:2]=(n[:,:,:2]-.5)*.675+.5
    broad,rough,flake=a.noise(6,11),a.noise(37,68),a.noise(181,127)
    rubber=a.noise(13,64)*.099+.091*a.noise(26,12)
    wear=rough*.321+flake*.461+broad*.261+rubber+.235*a.grit
    stop=ramp((wear-.342)*3)
    a.layer(1,(.673,.659,.589),.685+.099*broad+.064*a.grit,mm=.114*flake+.072*a.grit)
    a.layer(ramp((rough+.54*broad+.41*a.grit-.18)*1.014)*.63,(.248,.221,.19),.797,mm=-.177,occlusion=.924)
    a.layer(stop,to_linear(c)*.62,.751-.158*flake,mm=-.46,occlusion=.874)
    a.opacity=1-ramp((wear-.601)*17)
    return a.maps(maps.root,'chip')


def streaks(maps):
    a=Laminate(512,7403,(1.36,1.136))
    cloud=a.noise(10,4)
    run=a.noise(164,6)
    dirt=a.noise(69,14)
    horizon=.127+.078*cloud+.05*run+.014*a.grit
    moisture=ramp((horizon-a.v)*6.9)
    g=a.noise(139,142)
    a.layer(1,[.429,.395,.314],.833,mm=.281*g)
    a.layer(moisture,[.146,.105,.056],.568,mm=.114*run)
    a.layer(ramp((.17+.23*cloud+.21*dirt+.144*run+.063*a.grit-a.v)*3.92)*.61,(.069,.062,.041),.793,.08,mm=.112*g,occlusion=.76)
    a.layer(ramp((.39+.16*cloud+.051*run+.026*a.grit-a.v)*5)*.153,(.173,.184,.094),.89,mm=.023*a.grit)
    a.opacity=1-ramp((a.v-(.091+.16*dirt+.12*cloud+.061*run+.043*a.grit))*24)
    return a.maps(maps.root,'salt')


def spill(maps):
    a=Laminate(512,34789,(.65,1.07))
    u,v=a.u*2-1,a.v*2-1
    c,n,orm=maps.source("asphalt_02",512)
    a.normal=n
    rough=a.noise(17,44)
    flakes=a.noise(171,104)
    x=u+.061*rough;y=v+.064*flakes
    radius=np.hypot(x,y)+a.noise(8)*.153+a.grit*.043
    oil=ramp((.41+.126*rough-radius)*3)
    a.layer(1,to_linear(c)*.57,.724+rough*.05,mm=.169*flakes)
    a.layer(ramp((.85-radius)*2.25),(.023,.019,.016),.375+.13*rough,.091,.051*rough)
    a.layer(oil,(.011,.013,.012),.244+.071*a.grit,.164,.046)
    a.opacity=ramp((.71-radius+.195*rough+.147*flakes+.117*a.grit)*6.4)
    return a.maps(maps.root,'spill')


def laminateRoad(o,pal,maps):
    M=bpy.data.materials
    files=lane_paint(maps)
    for label,tint in [('Traffic marking off-white',(.947,.92,.866)),('Traffic marking oxidized amber',(.892,.524,.065))]:
        coat(M[label],maps,files,tint,False,True)
    stains=coat(pal.plain('Weather oil residue',(.065,.064,.061)),maps,spill(maps),mask=True)
    p=Shell('Drip marks on the crown','drips')
    rng=random.Random(9436)
    for x,y in [(-1.094,-4.064),(5.36,-4.239),(11.77,-4.498),(7.288,-8.811),(-17.41,-8.546),(-10.11,-4.153),(22.09,-5.076),(26.476,-8.603),(-3.06,-7.199)]:
        for i in range(4):
            a,b=x+rng.uniform(-.56,.47),y+rng.uniform(-.19,.184)
            r=rng.uniform(.199,.518) if i==0 else rng.uniform(.059,.174)
            q=rng.uniform(.51,1.28)
            def at(t,h):
                yy=b+h*r*q
                return a+t*r,yy,road_z(yy)+.0021+.00014*i
            p.sheet(samples(-1,1,4),samples(-1,1,8),at,(0,0,1),stains)
    extend(o['district.street.traffic_paint'],p)
    lacquer=enamel(maps)
    for label,tint in [('Street lamp painted iron',(.043,.053,.045)),('Public bench cast ends',(.061,.077,.062))]:
        if M.get(label):coat(M[label],maps,lacquer,tint)


def fronts(o,pal,maps):
    from MarketRow import SHOPS
    M=bpy.data.materials
    canvas=linen(maps)
    paints=enamel(maps)
    mineral=coat(pal.plain('Limestone salts and dust',(.314,.241,.218),.82,double=True),maps,streaks(maps),mask=True)
    cloth=coat(M['Unbleached sailcloth'],maps,canvas,(.819,.761,.678))
    cloth['antFabricSheen']=.21
    for shop in SHOPS:
        fabric=coat(M[shop.name+' striped duck'],maps,canvas,shop.canvas)
        fabric['antFabricSheen']=.206
        coat(M[shop.name+' painted millwork'],maps,paints,tuple(.773*v for v in shop.trim))
        coat(M[shop.name+' spandrel'],maps,paints,tuple(.789*v for v in shop.accent))
        prefix='street.'+shop.name
        trim=o[prefix+'.stock']
        p=Shell('Salts at splash height','marks',1.19)
        for s in (-1,1):
            cx=shop.center+s*(shop.width*.5-.139)
            p.sheet(samples(-.157,.157,8),[0,.52,1],lambda x,t:(cx+x,-.168,.031+.357*t),
                    (0,-1,0),mineral)
        for i in range(shop.bays):
            unit=shop.width/shop.bays
            x=shop.center+unit*(i+.5-.5*shop.bays)
            h=.175 if i==shop.bays//2 else .472
            p.sheet(samples(.104-unit/2,unit/2-.104,9),[0,.45,1],lambda u,v:(x+u,-.072,.021+v*h),
                    (0,-1,0),mineral)
        extend(trim,p)
    for suffix,shade in [('pear',(.021,.128,.102)),('merlot',(.174,.017,.016)),('delivery',(.383,.049,.028)),
                          ('butter',(.531,.268,.071)),('harbor',(.038,.089,.121))]:
        mat=M.get('Baked lacquer '+suffix)
        if not mat:continue
        node=mat.node_tree.nodes['Principled BSDF']
        node.inputs['Coat Weight'].default_value=.846 if suffix=='pear' else .647
        node.inputs['Coat Roughness'].default_value=.159 if suffix=='pear' else .234
        for n in mat.node_tree.nodes:
            if n.type=='MIX':
                for socket in n.inputs:
                    if socket.identifier=='B_Color':socket.default_value=(*shade,1.)
        mat.diffuse_color=(*shade,1)
    # Avoid a cantilevered black backing at either end of the street.
    for name,tint in [('Aged copper coping',(.296,.162,.066)),('Cast iron mullions',(.037,.039,.032))]:
        coat(M[name],maps,paints,tint)


def counters(o,pal,maps):
    # Roughness variation across horizontal work areas and along the chrome foot rail.
    M=bpy.data.materials
    m=M.get('Sea glass counter enamel')
    if m:coat(m,maps,enamel(maps),(.055,.156,.14))
    a=Laminate(512,2765,(1.51,.53))
    wear=sat(a.noise(97,301)*.5+.17*a.grit+.16*a.noise(9)*.71+.337)
    hairline=a.noise(6,448)
    a.layer(1,(.681,.697,.712),.149+.037*hairline+.034*a.grit,.977,.0037*hairline)
    a.layer(wear*.221,(.267,.249,.223),.452,.564,-.021)
    for i in range(7):
        angle=a.rng.uniform(-1.47,1.47)
        u=a.rng.uniform(.27,.74)
        v=a.rng.uniform(.14,.81)
        dist=(a.u-u)*cos(angle)+(a.v-v)*sin(angle)
        t=(a.v-v)*cos(angle)-(a.u-u)*sin(angle)
        film=ramp((.0028-abs(dist))*329)*ramp((.079-abs(t))*19)
        a.layer(film*.519,(.435,.421,.39),.422,.725,-.039)
    m=M.get('Polished diner chrome')
    if m:coat(m,maps,a.maps(maps.root,'brushed'))
    if M.get('Oxblood pleated vinyl'):
        a=Laminate(1024,3648,(.94,.94))
        c,n,r=maps.source('brown_leather',1024)
        a.normal=n
        a.normal[:,:,:2]=.5+.423*(n[:,:,:2]-.5)
        worn=a.noise(3,5)+.211*a.noise(43,25)+.107*a.grit
        creases=np.clip(abs(a.noise(10,66))-.422,0,.12)
        a.layer(1,np.array([.208,.018,.011])[None,None,:]*(.58+1.23*c[:,:,0:1]),.431+.35*(r[:,:,1]-.5),0,.091*a.noise(242,187))
        a.layer(sat(worn-.312)*.7,(.294,.077,.029),.596,0.,-.073)
        a.layer(creases,(.064,.007,.003),.672,.0,-.34,.655)
        coat(M['Oxblood pleated vinyl'],maps,a.maps(maps.root,'red-hide'),vt=True)


def build(group,export,o,pal,maps):
    if group=='MainStreet':fronts(o,pal,maps)
    if group=='Redbird':counters(o,pal,maps)
    if group=='PublicRealm':laminateRoad(o,pal,maps)
