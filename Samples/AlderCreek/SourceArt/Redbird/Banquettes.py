"""Redbird split-back booths. All dimensions in metres, shared collision datum 849 mm."""
from math import cos,sin,pi,tau,exp,sqrt
from Panels import Panel,perimeter
from CoachSurface import samples,arc
from Buildings import extend
import numpy as np
from Surface import packed
from TownMaterials import tile_noise,png

BAYS=(1.6,4.1,6.6)
TOP=.849
X=-3.77

def renew(obj,p):
    obj.modifiers.clear()
    extend(obj,p,replace=True)

def ring(p,x,y,z,width,depth,radius,wire,m):
    path=[(u,v,z) for u,v in perimeter(x,y,width,depth,radius,steps=9)]
    p.sweep(path+path[:1],wire,m,7)

def bench(p,f,idx):
    # Recessed plinth with return ends, toe kick and ribbed stainless scratch guards.
    def frame(heights,m):
        p.press([(z,0,y,w,h,r)for z,y,w,h,r in heights],m)
    frame([(.001,.025,1.074,.289,.037),(.072,.025,1.078,.29,.041),
           (.109,.022,1.133,.325,.055)],f.black)
    frame([(.09,.018,1.146,.332,.055),(.101,.018,1.151,.335,.059),(.118,.017,1.161,.341,.064),
           (.395,.017,1.161,.341,.064),(.413,.017,1.158,.34,.064)],f.base)
    for h in (.12,.339,.367,.389):
        ring(p,0,.017,h,1.162,.341,.064,.005 if h>.344 else .008,f.chrome)
    for s in (-1,1):
        p.box((s*1.163,0,.223),(.005,.474,.142),f.steel)
        for j in range(6):
            p.sweep([(s*1.166,-.229,.164+.023*j),(s*1.166,.229,.164+.023*j)],.0047,f.chrome,8)
        p.roll((s*1.16,0,.223),(s,0,0),[(0,.061),(.012,.061),(.017,.058),(.019,.054)],f.chrome,44,True)
        p.roll((s*1.179,0,.223),(s,0,0),[(0,.049),(.002,.048)],f.enamel,44,True)
        for j in (-1,0,1):
            p.sweep([(s*1.182,-.03,.221+.013*j),(s*1.184,0,.213+.013*j),
                     (s*1.182,.03,.221+.013*j)],.0028,f.brass,7)
        for y in (-.207,.207):p.fastener(s*1.166,y,.223,.006,f.steel,f.black,s)
    # Box cushion: softened corners, seat roll, compressed lower welt and a
    # subtle pair of depressions over the two occupied foam pads.
    frame([(.397,-.069,1.10,.244,.062),(.405,-.069,1.144,.268,.064),
        (.421,-.069,1.163,.28,.071),(.464,-.069,1.173,.286,.074),
        (.519,-.069,1.172,.286,.075),(.542,-.069,1.166,.282,.078),
        (.555,-.069,1.154,.272,.081),(.56,-.069,1.14,.26,.088)],f.hide)
    for h in (.426,.535):
        ring(p,0,-.069,h,1.172,.286,.075,.0052,f.piping)
    def cover(x,v):
        y=-.069+.268*v
        dent=sum(exp(-((x-k)/.306)**2-((v-.147)/.67)**2) for k in (-.611,.472))
        z=.559+(1-(x/1.145)**16)*(1-v*v)**.64*(.034-.021*dent+.003*sin(x*19+idx))
        return x*(1-.021*v**10),y,z
    p.sheet(samples(-1.145,1.145,72),samples(-1,1,22),cover,(0,0,1),f.hide,(3.62,.722))
    # Radiused top rolls taper into the front cushion. The second layer is a
    # continuous upholstered surface with channel compression and sewn inlays.
    frame([(.412,.226,1.149,.137,.059),(.547,.226,1.171,.143,.066),(.652,.235,1.175,.14,.061),
        (1.128,.284,1.173,.095,.068),(1.22,.284,1.169,.095,.073),
        (1.265,.284,1.155,.089,.074),(1.293,.284,1.131,.073,.069),
        (1.314,.284,1.089,.036,.033),(1.317,.284,1.057,.014,.011)],f.hide)
    for s in (-1,1):
        path=[(1.161,.148,.515),(1.173,.153,.604),(1.173,.245,1.162),
            (1.168,.249,1.219),(1.155,.257,1.26),(1.139,.269,1.283),
            (1.104,.277,1.307),(1.086,.284,1.311),(1.043,.284,1.294)]
        p.sweep([(s*x,y,z) for x,y,z in path],.0064,f.piping,9)
    def point(u,v,d=0):
        x=u*(1.134-.028*v**16)
        z=.555+v*(.708+.018*cos(2.9*u))
        along=(u+1)*7
        pinch=exp(-(sin(pi*along)/.194)**2)
        dist=(1-u**22)*(.027+.033*sin(pi*v)**.75+.016*abs(sin(pi*along))**.5-.014*pinch)
        y=.088+.097*v+.012*v**10-dist+.0009*sin(u*83+9*v)-d
        return x,y,z
    def seam(u):
        return .608+.134*abs(u)+.049*cos(u*2*pi)
    span=samples(-1,1,196)
    for low,high,m in ((lambda u:0,seam,f.hide),(seam,lambda u:seam(u)+.162,f.cream),
                       (lambda u:seam(u)+.162,lambda u:1,f.hide)):
        p.sheet(span,samples(0,1,16),lambda u,t:point(u,low(u)*(1-t)+high(u)*t),
                (0,-1,0),m,(3.56,1.164 if low(0)==0 else .382))
    for gap in (0,.162):
        p.sweep([point(u,seam(u)+gap,.0014)for u in span],.0036,f.piping,7)
    p.sweep([point(u,.998)for u in span],.006,f.cream,7)
    for j in range(1,14):
        u=(j-7)/7
        p.sweep([point(u,t,.001)for t in samples(.027,.994,30)],.0015,f.wine,6)
        if j%2:
            q=point(u,seam(u)+.082,.004)
            p.roll(q,(0,-1,0),[(0,.014),(.011,.014),(.014,.011),(.016,.006)],f.enamel,16,True)

def laminate(f):
    # Mica chips at three scales, with pore-level orange peel in the lacquer.
    n=1536
    y,x=np.indices((n,n),dtype='f')/n
    rng=np.random.default_rng(8100)
    def fleck(k,a,b):
        c=tile_noise(n,k,k,rng)
        return np.clip((c-a)*b,0,1)
    w=tile_noise(n,9,8,rng)
    g=tile_noise(n,122,148,rng)
    chip=fleck(75,.56,13)
    amber=fleck(188,.61,9)
    shell=fleck(255,.43,12)
    grain=rng.normal(0,.014,(n,n)).astype('f')
    peel=.027*g+.022*shell+.037*amber+.087*chip+.31*grain
    rgb=np.array([.819,.765,.652],np.float32)*(1+.049*w+.026*g+grain)[...,None]
    for m,col in ((amber,[.582,.413,.229]),(chip,[.368,.468,.427]),(shell,[.937,.927,.883])):
        rgb+=(col-rgb)*m[...,None]*.72
    files=f.paths('cracked-ice')
    for path,pix in zip(files,[rgb,np.dstack((.5+peel-np.roll(peel,1,1),.5+peel-np.roll(peel,1,0),np.ones_like(x))),
        np.dstack((.985-.039*amber,.297+.055*w+.037*g+grain,x*0))]):
        png(path,packed(pix))
    return f.textured('Almond boomerang laminate',files)

def table(p,f):
    for x in (-.673,.673):
        p.turned((x,0,0),[(.181,.002),(.184,.006),(.185,.014),(.183,.019)],f.black,48)
        p.turned((x,0,0),[(.181,.012),(.184,.018),(.181,.028),(.173,.031),(.132,.043),
            (.097,.056),(.083,.068),(.072,.081),(.065,.113),(.063,.118)],f.chrome,56)
        p.turned((x,0,0),[(.064,.114),(.064,.13),(.056,.132),(.056,.62),(.063,.623),
                           (.064,.712),(.117,.73),(.122,.748)],f.steel,48)
        for z in (.153,.173,.199,.604,.631,.655):
            p.sweep([(x+.057*cos(a),.057*sin(a),z)for a in arc(44)],.0036,f.chrome,7)
        for a in arc(5)[:-1]:
            p.turned((x+.151*cos(a),.151*sin(a),.033),[(.009,0),(.009,.005),(.007,.006)],f.steel,6)
    p.press([(.711,0,0,1.031,.327,.048),(.754,0,0,1.045,.334,.054)],f.base)
    p.press([(.743,0,0,1.071,.377,.098),(.75,0,0,1.088,.395,.107),
             (.758,0,0,1.09,.396,.109),(.834,0,0,1.09,.396,.109),
             (.841,0,0,1.086,.393,.106)],f.steel)
    for z in (.754,.768,.779,.79,.801,.812,.823,.836):
        ring(p,0,0,z,1.09,.396,.109,.0054 if z in (.754,.836) else .0039,f.chrome)
    p.press([(.835,0,0,1.086,.391,.102),(.842,0,0,1.086,.392,.104),
            (.847,0,0,1.083,.389,.101),(TOP,0,0,1.078,.384,.097)],f.mica,steps=14,project=True,repeat=.91)

def furnish(o,f):
    f.hide=f.surface('leather_red_02',(.652,.49,.523),.418,.58,'Cardinal channel quilt')
    f.cream=f.surface('leather_white',(1,.889,.731),.441,.65,'Custard channel quilt')
    f.piping=f.plain('Claret leather cord',(.263,.023,.011),.42)
    f.mica=laminate(f)
    seats=Panel('Streamline booths','booths',.574)
    tops=Panel('Pedestal tables','tables',.513)
    for i,y in enumerate(BAYS):
        for sign in (-1,1):
            at=len(seats.vertices)
            bench(seats,f,2*i+sign)
            seats.pose(at,X,y+sign*.77,0,0 if sign>0 else pi)
        at=len(tops.vertices)
        table(tops,f)
        tops.pose(at,X,y,0,0)
    renew(o['redbird.booths'],seats)
    renew(o['redbird.tables'],tops)
