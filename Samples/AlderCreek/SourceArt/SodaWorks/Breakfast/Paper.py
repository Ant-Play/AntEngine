"""Props from the Redbird print stock. UVs run from the lower left of each page."""
from math import sin, cos, pi, tau
from CoachSurface import samples


class Press:
    def __init__(self, p, f):
        self.p=p
        self.f=f
        self.ink=f.palette.plain('Redbird letterpress forms',(1,1,1),.691,double=True)
        graph=self.ink.node_tree
        src=f.maps.texture(graph,f.work/'tickets.png',0)
        graph.links.new(src.outputs[0],graph.nodes['Principled BSDF'].inputs['Base Color'])

    def page(self,key,point,nu=1,nv=1):
        p=self.p
        i0=len(p.vertices)
        for j in range(nv+1):
            for i in range(nu+1):
                p.vertices.append(point(i/nu,j/nv))
        def uv(i,j):
            return (key%4+.009+.982*i/nu)*.25,(1-key//4+.005+.99*j/nv)*.5
        for j in range(nv):
            for i in range(nu):
                a=i0+j*(nu+1)+i
                p.face((a,a+1,a+2+nu,a+1+nu),self.ink,True,
                       (uv(i,j),uv(i+1,j),uv(i+1,j+1),uv(i,j+1)))

    def holder(self,x,y,angle,price=False):
        p,f=self.p,self.f
        start=len(p.vertices)
        h=.162 if price else .256
        w=.104 if price else .158
        p.press([(0,0,0,.044,.557*w,.011),(.003,0,0,.044,.557*w,.011),
                 (.011,0,0,.041,.53*w,.01),(.013,0,0,.04,.52*w,.009)],f.steel,6)
        p.press([(.013,0,0,.031,.51*w,.006),(.016,0,0,.031,.51*w,.006),
                 (.026,0,0,.027,.485*w,.007)],f.chrome,5)
        p.box((0,0,.029),(.015,w+.006,.017),f.brass)
        for s in (-1,1):
            self.page(7 if price else 0,lambda u,v:(
                s*(.005-.003*v+.0017*sin(u*pi)),s*(u-.5)*w,.031+h*v),6,3)
        for side in (-1,1):
            p.sweep([(0,side*(w*.5+.001),.024),(0,side*(w*.5+.001),h+.031),(0,0,h+.031)],
                     .0023,f.brass,8)
        p.pose(start,x,y,1.117,angle)

    def clips(self):
        p,f=self.p,self.f
        # Order slips bend away from the rail. Two separate jaws hold each check.
        for j,y in enumerate((2.585,3.175,3.292,3.403,5.964,6.082)):
            a=.073*sin(j*5+2)
            z=1.897+.005*cos(j*3)
            def slip(u,v):
                d=.151*(1-v)
                return (4.455-.266*d-.009*sin(2*pi*v+.54*j)-.005*u*u,
                        y-.093*(u-.5)+a*d,z-d+.005*sin(pi*u+.86*j)*(1-v))
            self.page(2+j%2,slip,5,14)
            p.roll((4.484,y-.014,1.888),(0,1,0),[(0,.024),(.029,.024)],f.steel,18,True)
            p.sweep([(4.473,y,1.907),(4.447,y,1.912),(4.438,y,1.879),(4.45,y,1.871)],
                    .003,f.brass,8)
            p.box((4.44,y,1.88),(.007,.026,.016),f.black)

    def check(self,x,y,angle):
        p,f=self.p,self.f
        a=len(p.vertices)
        p.press([(0,0,0,.089,.06,.006),(.003,0,0,.089,.06,.006),
                 (.005,0,0,.087,.058,.006)],f.wine,6)
        p.box((0,0,.008),(.167,.108,.006),f.bone)
        for j in range(2):
            self.page(2,lambda u,v:(.166*(v-.5),.105*(.5-u)+.001*j*v,
                                   .0114+j*.00055+.003*(u*(1-v))**6),6,7)
        p.box((.081,0,.014),(.017,.059,.007),f.steel)
        p.sweep([(.064,.022,.012),(.078,.022,.022),(.085,0,.022),(.078,-.022,.022),
                (.064,-.022,.012)],.0017,f.chrome)
        # A sharpened, painted hexagonal pencil.
        axis=(.956,.294,0)
        at=(-.065,-.037,.0156)
        p.roll(at,axis,[(0,.0003),(.003,.001)],f.ink,9,True)
        p.roll(at,axis,[(.003,.001),(.016,.004)],f.thread,10,True)
        yellow=f.plain('Taxi lacquer',(.756,.325,.031),.39)
        p.roll(at,axis,[(.016,.004),(.121,.004)],yellow,6,True)
        p.roll(at,axis,[(.121,.0042),(.13,.0042)],f.brass,12,True)
        p.roll(at,axis,[(.13,.004),(.137,.004)],f.wine,12,True)
        p.pose(a,x,y,1.117,angle)

    def receipt(self):
        # A torn cash tape left at the change side of the drawer.
        self.page(1,lambda u,v:(2.803+.197*v+.006*u,2.57-.076*u+.071*v,
                  1.118+.0006*sin(14*v)+.017*(1-v)**7+.007*v**11+.002*(u-.5)**2),6,28)

    def sugar(self,x,y,z,angle,raw):
        p=self.p
        a=len(p.vertices)
        def packet(u,v):
            return (.077*(v-.5),.042*(.5-u),.0009+.0062*(sin(pi*u)*sin(pi*v))**.52
                    +.00048*sin(8*u+5*v)+.00035*cos(tau*9*u))
        self.page(4+int(raw),packet,10,9)
        p.box((0,0,.00023),(.076,.041,.00042),self.f.bone)
        p.pose(a,x,y,z,angle)

    def bags(self):
        p,f=self.p,self.f
        kraft=f.plain('Kraft',(.337,.167,.064),.669)
        for j in range(2):
            start=len(p.vertices)
            p.press([(0,0,0,.04,.063,.008),(.005,0,0,.047,.065,.009),(.022,0,0,.05,.065,.011),
                     (.159,0,0,.049,.065,.015),(.198,.003,0,.034,.065,.014),(.213,.006,0,.009,.07,.006),
                     (.22,.006,0,.006,.071,.004)],kraft,6)
            p.box((.008,0,.218),(.021,.141,.022),kraft)
            p.box((-.004,0,.214),(.002,.119,.003),f.brass)
            self.page(6,lambda u,v:(-.0504-.0004*sin(pi*v),(.5-u)*.094,.023+.136*v),3,5)
            p.pose(start,4.693+.139*j,6.104+.111*j,1.,.131-.29*j)

    def set_out(self):
        self.holder(3.57,5.79,.449)
        self.holder(2.887,1.782,.23,True)
        self.clips()
        self.check(2.737,5.462,-.214)
        self.receipt()
        self.sugar(2.829,4.197,1.117,-.749,True)
        self.sugar(2.752,4.139,1.117,.531,False)
        self.sugar(2.955,5.887,1.117,-1.112,False)
        self.bags()
