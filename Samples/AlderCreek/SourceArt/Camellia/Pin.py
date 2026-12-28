"""Jeweller's enamel camellia with a filigree comb and two laurel leaves."""
from math import pi,tau,sin,cos
from mathutils import Vector
from Uniform import Panel,assemble,samples,arc

def finish(f):
    p=Panel('Hair ornament','bloom',.057)
    gold=f.paint('Burnished brass',(.549,.291,.101),.26)
    gold.node_tree.nodes['Principled BSDF'].inputs['Metallic'].default_value=.91
    pale=f.paint('Ivory enamel',(.797,.701,.543),.256)
    blush=f.paint('Shell enamel',(.781,.517,.371),.244)
    pearl=f.paint('Gold orient',(.921,.798,.557),.193)
    green=f.paint('Jade enamel',(.013,.146,.133),.295)
    for mat in (pale,blush,green,pearl):
        mat.node_tree.nodes['Principled BSDF'].inputs['Coat Weight'].default_value=.418
        mat.use_backface_culling=False
    origin=Vector((.083,-.049,1.599))
    n=Vector((.747,-.648,.136)).normalized()
    a=Vector((0,0,1)).cross(n).normalized()
    b=n.cross(a)
    def local(x,y,z):return origin+(x*a+y*b+z*n)*.001
    p.roll(origin,n,[(-.015,.009),(-.002,.012),(.0008,.0119)],gold,35,True)
    for layer in range(3):
        count=(8,6,5)[layer]
        length=(22.8,16.7,10.7)[layer]
        width=(8.08,7.25,5.229)[layer]
        for j in range(count):
            phi=j*tau/count+.53*layer
            def petal(t,v):
                r=1.4+(length-1.4)*t-1.42*v*v*t
                arc=width*v*(.12+.88*sin(pi*t*.831)**.58)
                axis=phi+.237*t
                lift=layer*2.7+(.373+layer*.137)*r+2.901*v*v*t+1.113*sin(1.42*pi*t+v*.62)
                return local(r*cos(axis)-arc*sin(axis),r*sin(axis)+arc*cos(axis),lift)
            p.sheet(samples(.01,1.,10),samples(-1.,1.,8),petal,n,pale if not layer else blush)
            p.sweep([petal(.997,k) for k in samples(-1,1,14)],.00042,gold,6)
    p.roll(origin,n,[(.007,.0052),(.0127,.0054),(.014,.0042)],gold,32,True)
    p.oval(local(0,0,14),(.00428,.00428,.00428),pearl,11,17)
    for j in range(2):
        angle=(2.17,-.266)[j]
        def leaf(t,v):
            u=14+26*t
            outward=v*6*sin(pi*t)**.62
            return local(u*cos(angle)-outward*sin(angle),u*sin(angle)+outward*cos(angle),
                        4.4-5.6*t+2.48*v*v+1.24*sin(4*t))
        p.sheet(samples(.01,.99,16),samples(-1.,1.,5),leaf,n,green)
        for u in (-1,0,1):
            p.sweep([leaf(t,u) for t in samples(.01,.99,15)],.00059,gold,7)
    for r in (26,30):
        p.sweep([local(t,r*.53+.193*t,-.0068*t*t+3.75)for t in samples(-26,26,21)],.001,gold,8)
    # A folded silk loop at the rear holds the two twists in place.
    silk=f.paint('Myrtle silk',(.012,.081,.069),.453)
    silk.use_backface_culling=False
    silk['antFabricSheen']=.26
    for sign in (-1,1):
        def wrap(t,v):
            x=sign*(.011+.031*t+.007*v)
            z=1.548-.061*t+.009*sign-.004*v*sin(pi*t)
            y=.096+.023*t-.023*t*t+.011*v+.00411*sin(t*pi*2)
            return x,y,z
        p.sheet(samples(0,1,17),samples(-1,1,7),wrap,(0,1,0),silk)
        p.sweep([wrap(t,.966)for t in samples(0,1,17)],.000489,gold,6)
    p.oval((0,.087,1.551),(.027,.013,.014),silk,12,28)
    p.roll((0,.096,1.551),(0,1,0),[(.001,.0095),(.004,.0094),(.006,.007)],gold,26,True)
    p.oval((0,.102,1.551),(.0057,.0035,.0057),pearl,8,16)
    assemble(f,p,'camellia',lambda v:{'head':1.})
