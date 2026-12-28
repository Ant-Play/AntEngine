"""Interior trims of an American lunch car. Room convention +X to the bar, +Y to the kitchen."""
import bpy
from math import sin,cos,pi,tau
from Buildings import extend
from Panels import Panel
from CoachSurface import arc,samples
import Stockroom


def barrel(p,f):
    ivory=Stockroom.lacquer(f)
    def vault(x):return 3.286-.185*(x/5.2)**2
    # Rolled sheets inside the existing structural soffit. Narrow longitudinal
    # strips divide the high-gloss centre field from its painted coves.
    for i,(a,b) in enumerate(((-5.19,-4.69),(-4.69,-3.61),(-3.61,-.923),(-.923,-.518),(-.518,.518),
                               (.518,.923),(.923,3.61),(3.61,4.69),(4.69,5.19))):
        p.sheet(samples(a,b,31),[.19,7.78],lambda x,y:(x,y,vault(x)),(0,0,-1),
                f.alloy if i in (0,3,5,8) else ivory,scale=((b-a)/.81,8.51))
        for edge in (a,b):
            p.sweep([(edge,.19,vault(edge)-.007),(edge,7.78,vault(edge)-.007)],.013,f.chrome,10)
    for j in range(9):
        y=.206+j*.941
        p.sweep([(x,y,vault(x)-.012)for x in samples(-5.17,5.17,64)],.018,f.steel,10)
        for x in (-4.563,-2.283,-.711,.711,2.283,4.563):
            p.turned((x,y,vault(x)-.038),[(.012,0),(.014,.007),(.014,.014)],f.brass,12)
    for x in (-4.97,4.97):
        p.box((x,3.99,3.104),(.45,7.61,.081),f.steel)
        p.box((x,3.99,3.051),(.48,7.6,.025),f.chrome)
        p.box((x,3.99,3.028),(.45,7.61,.024),f.brass)
    for x,y in ((.681,1.638),(.681,4.61),(.681,6.488)):
        z=vault(x)-.041
        p.box((x,y,z),(.398,.504,.04),f.alloy)
        p.box((x,y,z-.021),(.348,.455,.009),f.ink)
        for j in range(14):
            p.box((x-.153+.0234*j,y,z-.027),(.015,.449,.012),f.steel)
    # Trim and stepped opal diffusers on the six original lamps. Their
    # authored cone origins remain below the shade.
    for y in (1.60,4.1,6.6):
        for x in (-3.77,2.17):
            ceiling=vault(x)
            p.turned((x,y,ceiling-.086),[(.016,0),(.022,.012),(.024,.038),(.056,.052),
                      (.08,.064),(.086,.079),(.086,.089)],f.steel,32)
            for h,r in ((2.532,.253),(2.565,.24),(2.647,.137),(2.679,.084)):
                p.sweep([(x+r*cos(a),y+r*sin(a),h)for a in arc(48)],.0048,f.brass,7)
            p.turned((x,y,2.681),[(.048,0),(.055,.006),(.055,.033),(.036,.038),
                     (.035,.065),(.021,.081)],f.chrome,32)
            p.sweep([(x+.202*cos(a),y+.202*sin(a),2.515) for a in arc(54)],.005,f.chrome,9)
    for z in (2.447,2.479,2.906,3.056):
        p.box((0,.198,z),(10.41,.057,.028),f.steel)
    for i in range(63):
        x=-5.07+.164*i
        p.box((x,.206,2.695),(.161,.014,.38),ivory)
        p.box((x-.08,.219,2.695),(.005,.018,.384),f.brass)


def windows(p,f):
    curtain=Stockroom.curtain(f)
    rabbet=bpy.data.materials['Sea glass counter enamel']
    for side in (-1,1):
        cx=side*3.04
        for z,t,w,material in ((.972,.068,.198,f.steel),(1.019,.025,.227,f.chrome),
                               (1.045,.018,.211,rabbet),(2.238,.018,.036,f.black),
                               (2.257,.011,.046,f.brass),(2.385,.028,.058,f.steel)):
            p.box((cx,.139,z),(4.59,w,t),material)
        for r,z in ((.009,.904),(.013,.828),(.008,.131),(.012,.054)):
            p.sweep([(cx-2.26,.204,z),(cx+2.26,.204,z)],r,f.chrome,9)
        # Rolled gasket strips, casement latches, toe trims and front wainscot.
        for offset in (-2.28,-1.16,0,1.16,2.28):
            x=cx+offset
            p.box((x,.087,1.707),(.057,.087,1.378),f.alloy)
            for edge in (-1,1):
                p.box((x+edge*.031,.07,1.712),(.008,.049,1.339),f.black)
                p.box((x+edge*.022,.135,1.707),(.007,.013,1.35),f.chrome)
            p.box((x,.139,1.173),(.054,.017,.117),f.steel)
            p.sweep([(x,.142,1.166),(x,.185,1.166),(x+.069*side,.188,1.169)],.007,f.brass)
            p.box((x,.201,.48),(.027,.042,.826),f.steel)
            for z in (1.12,1.219,2.259):
                p.roll((x,.15,z),(0,1,0),[(0,.006),(.002,.006),(.004,.004)],f.chrome,9,True)
        for j in range(4):
            x=cx+(j-1.5)*1.135
            p.box((x,.184,.481),(1.084,.023,.613),rabbet)
            for sign in (-1,1):
                p.box((x+.531*sign,.207,.48),(.013,.018,.606),f.brass)
                p.box((x,.207,.483+sign*.299),(1.076,.018,.014),f.brass)
        p.sweep([(cx-2.24,.221,1.667),(cx+2.24,.221,1.667)],.009,f.brass,12)
        for offset in (-2.21,0,2.21):
            p.sweep([(cx+offset,.114,1.637),(cx+offset,.221,1.667)],.013,f.steel)
        # Gather cloth at the windows' outer edges so seated guests keep a sightline.
        for j in range(4):
            x0=cx-2.19+j*1.115
            span=(.87,.492,.632,.814)[j if side==1 else 3-j]
            x0+=(1.05-span) if j>1 else 0.
            def point(u,t):
                a=tau*(u*9+.054*sin(3*t+4*u+j))
                x=x0+span*u+.026*t*(2*u-1)
                y=.229+(.021+.024*t)*cos(a)+.008*sin(2*a)
                return (x,y,1.643-.547*t-.009*sin(pi*u)+.014*sin(2*pi*u+.22*j)*t*t)
            p.sheet(samples(0,1,100),samples(0,1,17),point,(0,1,0),curtain)
            for r in range(10):
                x=x0+span*r/9
                p.sweep([(x,.223+.019*cos(a),1.656+.026*sin(a))for a in arc(16)],.0026,f.brass,6)
                p.box((x,.24,1.641),(.018,.014,.022),f.brass)
    # Round jamb stops at either side leave the working front door clear.
    for side in (-1,1):
        for z in (1.197,1.81):
            p.box((side*.762,.148,z),(.084,.073,.117),f.steel)
            for offset in (-.038,.038):
                p.roll((side*.762,.186,z+offset),(0,1,0),[(0,.008),(.006,.006)],f.brass,12,True)


def flooring(obj,f):
    mesh=obj.data
    deck=Stockroom.floor(f)
    slot=len(mesh.materials)
    mesh.materials.append(deck)
    uv=mesh.uv_layers.active.data
    changed=0
    for poly in mesh.polygons:
        if abs(poly.center.z)>.001 or poly.normal.z<.98 or poly.area<6:
            continue
        poly.material_index=slot
        for loop in poly.loop_indices:
            v=mesh.vertices[mesh.loops[loop].vertex_index].co
            uv[loop].uv=((v.x+v.y)/1.725,(v.y-v.x)/1.725)
        changed+=1
    if not changed:
        raise ValueError('Missing Redbird floor')
    mesh.update()


def restore(o,f):
    flooring(o['redbird.shell'],f)
    bar=o['redbird.bar']
    f.alloy=Stockroom.aluminum(f)
    p=Panel('Transoms and rolled roof','parlor.arch',.79)
    barrel(p,f)
    windows(p,f)
    extend(bar,p)
    return ['redbird.bar','redbird.shell']
