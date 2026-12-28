"""Joinery for the front bar, with a continuous work surface at the authored 1117 mm datum."""
from math import sin, cos, pi
from Buildings import extend, prune
from Panels import Panel
from CoachSurface import samples
from Coupe import typesetter
from Malt import mixer


def cabinet(p,f):
    oak = f.surface('oak_wood_planks',(.484,.39,.302),.44,.57,'Shellac on white oak')
    marble = f.surface('marble_01',(1,.971,.91),.31,.42,'Honed vein cut')
    green = f.milled('Jade apron',(.131,.287,.263),.324,0,136)
    def band(z,radius,mat,profile):
        p.press([(z+v,3.22,4.12,.72+offset,2.87+offset,radius+offset) for v,offset in profile],mat)
    # Counter nosing, thermal break and parallel swaging. Keep the end radius
    # through each layer instead of applying a uniform bevel to the entire asset.
    p.press([(0,3.235,4.12,.582,2.78,.132),(.14,3.235,4.12,.582,2.78,.132)],f.black)
    p.press([(.078,3.215,4.12,.617,2.824,.151),(.08,3.215,4.12,.62,2.828,.15),
             (.96,3.215,4.12,.62,2.828,.15)],green,14)
    for h in (.085,.189,.847,.92):
        p.press([(h+z,3.215,4.12,.62+d,2.828+d,.15+d)
                 for z,d in ((0,0),(.004,.016),(.007,.017),(.018,.017),(.023,0))],f.steel)
    for i in range(7):
        y=1.95+i*.72
        p.box((2.584,y,.531),(.033,.709,.621),f.black)
        for s in (-1,1):
            p.box((2.551,y+s*.349,.529),(.022,.011,.631),f.brass)
        # Slip-matched staves. The radial section gives each a different highlight.
        for j in range(14):
            yy = y-.3185+.049*j
            curve = [(2.565-.022*cos(a),yy+.02385*sin(a)) for a in samples(-pi*.5,pi*.5,9)]
            k = len(p.vertices)
            for z in (.223,.837):
                p.vertices.extend((x,b,z) for x,b in curve)
            n=len(curve)
            u0 = .061*i+.0674*j
            for l in range(n-1):
                a = k+l
                u = u0+.005*l
                q=.123*sin(11*j+3*i)
                p.face((a,a+n,a+n+1,a+1),oak,True,[(u,q),(u,q+.409),(u+.005,q+.409),(u+.005,q)])
    for z in (.205,.83):
        p.box((2.559,4.11,z+.006),(.064,5.081,.024),f.steel)
        p.box((2.526,4.11,z+.006),(.003,5.079,.006),f.brass)
    # Recess under the stone lip. Use a separate dark reveal at both edges.
    band(.941,.165,f.black,[(0,-.036),(.016,-.016),(.023,-.016)])
    band(.961,.164,f.steel,[(0,-.021),(.012,-.004),(.018,0),(.1,0),(.114,-.004)])
    for j in range(5):
        band(.984+j*.016,.164,f.chrome,[(0,0),(.002,.004),(.005,.005),(.008,.004),(.01,0)])
    band(1.069,.164,f.black,[(0,-.005),(.009,-.005)])
    p.press([(1.076,3.22,4.12,.716,2.866,.161),(1.079,3.22,4.12,.724,2.874,.169),
             (1.082,3.22,4.12,.726,2.876,.171),(1.109,3.22,4.12,.726,2.876,.171),
             (1.114,3.22,4.12,.724,2.874,.169),(1.117,3.22,4.12,.718,2.868,.163)],
             marble,18,repeat=1.5)
    # Narrow projecting end rails return to brackets, away from the five footrests.
    for y in (1.79,2.98,4.12,5.26,6.45):
        p.roll((2.596,y,.144),(-1,0,0),[(0,.043),(.012,.044),(.015,.041),(.02,.029),
            (.026,.018),(.089,.018),(.107,.024)],f.chrome,30,True)
    p.roll((2.484,1.617,.144),(0,1,0),[(0,.013),(.006,.019),(.019,.021),
           (4.987,.021),(5.0,.019),(5.006,.013)],f.brass,36,True)
    # An oval enamel maker's cartouche, raised brass lip and local script.
    mark = typesetter(p)
    for y in (1.95,4.11,6.27):
        for x,r,mat in ((2.538,.137,f.brass),(2.527,.126,green)):
            start = len(p.vertices)
            p.roll((x,y,.54),(-1,0,0),[(0,r),(.007,r),(.011,r-.003)],mat,72,True)
            p.vertices[start:] = [(a,y+(b-y)*1.94,z) for a,b,z in p.vertices[start:]]
        mark('Redbird',.382,lambda u,v:(2.515,y-u,.561+v),f.bone,True)
        mark('SODA    AND    PIE',.229,lambda u,v:(2.515,y-u,.475+v),f.brass)
        for s in (-1,1):
            p.fastener(2.517,y+.221*s,.54,.006,f.steel,f.black)


def fit(o,f):
    from Coffee import backsplash
    backsplash(o['redbird.bar'],f)
    target = o['redbird.counter']
    if not any(m.name=='Cherry mixer enamel' for m in target.data.materials):
        raise ValueError('Unexpected counter revision')
    # Retain the pastry, cake stand and place lettering as intact shells.
    def old(mat,a,b):
        return b.z <= 1.117 or (a.x>3.21 and 5.19<a.y and b.y<5.64)
    if not prune(target,old):
        raise ValueError('Original pedestal or mixer missing')
    for mod in list(target.modifiers):
        if mod.type=='WEIGHTED_NORMAL':
            target.modifiers.remove(mod)
    p = Panel('Swift mixer and waterfall counter','counter.fittings',.53)
    cabinet(p,f)
    mixer(p,f)
    extend(target,p)
    target['antVirtualGeometry'] = True
