"""Groom along the actual exposed surface in bind space, not a scalp sphere."""
from math import cos, sin, pi, tau
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree
import numpy as np
from PeopleSurface import packed, normal_encode, slopes, add_normal, add_roughness, roughness_rgb
from ResidentFeatures import smooth


def side_locks(person):
    mesh=person.parts['shaped-alpha-hair-cards'].data
    tree=BVHTree.FromPolygons([v.co.copy()for v in mesh.vertices],[p.vertices[:]for p in mesh.polygons])
    eye=person.centers['l']
    long=person.name=='Tess'
    rng=person.r
    for sign in (1,-1):
        # Fit overlapping contour splines on the near hemisphere of the lock.
        # Follow the median flow and split the path at silhouette discontinuities.
        for i in range(410):
            theta=rng.uniform(.32,1.98)
            twist=rng.uniform(.13,.64)
            phase=rng.uniform(0,tau)
            width=rng.uniform(.000076,.000259)
            lift=rng.uniform(.00018,.00183)
            if i%29==1:lift*=2.8
            count=36 if long else 24
            start=rng.uniform(.049,.104)
            stop=rng.uniform(-.341,-.149) if long else rng.uniform(-.087,-.026)
            path=[]
            for j in range(count):
                t=j/(count-1)
                height=start*(1-t)+stop*t
                a=theta+t*twist+.086*sin(t*tau+phase)+.097*sin(42*height)
                direction=Vector((sign*sin(a),-cos(a),0))
                center=Vector((.012*sin(-43*height)*smooth(0,.07,-height) if long else 0,
                    eye.y+.071,eye.z+height))
                q,_,_,_=tree.ray_cast(center+.227*direction,-direction,.189)
                if q is not None:
                    q+=direction*(lift+.00047*sin(11*t+phase))
                    if path and (path[-1]-q).length>(.026 if long else .014):
                        q=None
                if q is not None:path.append(q)
                if not q or j==count-1:
                    if len(path)>=6:
                        pts=[path[0]]+[(p0+p2)*.221+p1*.558 for p0,p1,p2 in zip(path,path[1:],path[2:])]+[path[-1]]
                        # Tuck roots back into the cap and taper the flyaway end.
                        pts[0]-=direction*(lift+.00154)
                        n=len(pts)
                        yield pts,[width*(.19+.81*max(0,sin(pi*k/(n-1)))**.47)for k in range(n)],rng.choice([0,0,0,1,1,2])
                    path=[]


def coils(person):
    mesh=person.parts['sweep'].data
    rng=person.r
    for i in range(78*5):
        # The underlayer has five curled guides per tuft, eleven rings apiece.
        ring=lambda j:[mesh.vertices[55*i+5*j+k].co.copy()for k in range(5)]
        centers=[sum(ring(j),Vector())*.2 for j in range(11)]
        normals=[(ring(j)[0]-centers[j]).normalized()for j in range(11)]
        for k in range(4):
            phase=tau*(k+rng.random())/4
            radius=rng.uniform(.0011,.00433)
            strand=rng.uniform(.00016,.000405)
            points=[]
            for j in range(16):
                t=(j+.23)/15.6
                p=t*10
                n=int(p)
                axis=(centers[n+1]-centers[n]).normalized()
                e=normals[n].lerp(normals[n+1],p-n).normalized()
                theta=phase+13.6*t
                offset=e*cos(theta)+axis.cross(e)*sin(theta)
                points.append(centers[n].lerp(centers[n+1],p-n)+offset*radius*sin(pi*t)**.42)
            yield points,[strand*(1-.88*(j/15)**4)for j in range(16)],rng.choice([0,0,1,1,2])


def groom(person):
    if person.name=='Nora':undercoat(person)
    hair=person.parts['sweep'].data
    mats=list(hair.materials)
    # Radial roughness comb, sampled across the strand in U. The pattern is
    # periodic at the back of each tube and slightly curves from root to tip.
    u,v=np.meshgrid(np.arange(512,dtype=np.float32)*tau/512,np.arange(256,dtype=np.float32)*tau/256)
    t=u+.042*np.sin(2*v+3*u)+.022*np.sin(7*u-v)
    grooves=np.sin(39*t)+.61*np.sin(71*t+.17*v)+.31*np.sin(125*t)+.39*np.sin(19*u+2*v)
    normal=packed(person.work,person.name,'Combed cuticle','cuticle-normal',normal_encode(slopes(grooves,.224,.32)))
    roughness=packed(person.work,person.name,'Cuticle roughness','cuticle-roughness',
        roughness_rgb(.528-.054*grooves+.034*np.cos(4*t-v)))
    for m in mats:
        add_normal(m,normal,.73)
        add_roughness(m,roughness)
        m['antFiberAnisotropy']=.74
        m.node_tree.nodes['Principled BSDF'].inputs['Specular IOR Level'].default_value=.197
    strands=list(coils(person) if person.name=='Nora' else side_locks(person))
    print('GROOM',person.name,len(strands),sum(len(line) for line,_,_ in strands),flush=True)
    if len(strands)<126:raise ValueError('Missing contour locks')
    person.strokes('Contour locks',strands,mats,'head',3)


def tailoring(person):
    mesh=person.parts[{'Nora':'fitted-coffeehouse-shirt','June':'cropped-olive-field-jacket',
                       'Tess':'paneled-theater-dress-bodice'}[person.name]].data
    # Oblique folds running out of the bent sleeve and armhole. Keep chest
    # insignia, button stands and the cut ends of the sleeves fixed.
    for v in mesh.vertices:
        x,y,z=abs(v.co.x),v.co.y,v.co.z
        tension=smooth(.126,.161,x)*(1-smooth(.192,.228,x))*smooth(1.17,1.29,z)*(1-smooth(1.35,1.48,z))
        if tension>0:
            ridge=192*(z+.78*x+.21*y)+1.3*sin(x*61+y*34)
            shift=tension*(.00157*sin(ridge)+.00055*sin(2*ridge-1.21)+.0013*sin(53*z+61*x))
            v.co+=v.normal*shift
    mesh.update()
    if person.name!='Nora':return
    fit_sleeves(person)
    thread=person.paint('Cuff backstitch',(.56,.67,.54),.82)
    thread['antFabricSheen']=.42
    for side in ('l','r'):
        obj=person.parts['shirt-cuff-'+side]
        vs=obj.data.vertices
        tree=KDTree(len(vs))
        for v in vs:tree.insert(v.co,v.index)
        tree.balance()
        def skin(point):
            _,i,_=tree.find(point)
            return {obj.vertex_groups[w.group].name:w.weight for w in vs[i].groups if w.weight>.0003}
        lines=[]
        for start in range(0,len(vs),8):
            a,b,c,d=[v.co.copy() for v in vs[start+2:start+6]]
            normal=(b-a).cross(c-a).normalized()
            if normal.dot(a-vs[start].co)<0:normal.negate()
            for f in (.052,.91):
                p=a.lerp(c,f);q=b.lerp(d,f)
                count=max(1,round((q-p).length/.0033))
                for i in range(count):
                    path=[p.lerp(q,(i+.09+.82*t)/count)+normal*(.00011+.00015*sin(pi*t)) for t in (0,.5,1)]
                    lines.append((path,[.000103,.000195,.000103],0))
        person.strokes('Cuff thread '+side,lines,[thread],skin,4)
    # Gather and pinch the knot, following the axis of the pulled bow.
    ribbon=person.parts['hairdress'].data
    eye=person.centers['l']
    center=Vector((-.0508,eye.y-.032,eye.z+.066))
    for v in ribbon.vertices:
        p=v.co
        q=p-center
        r=(q.x*q.x+q.y*q.y+q.z*q.z)**.5
        if r<.025:
            t=1-smooth(.013,.025,r)
            s=q.x+.22*q.z
            p.x+=t*(-.28*q.x+.33*q.z)
            p.z-=t*.176*q.x
            p.y+=t*(.00152*cos(s*762)+.00122*sin(s*1187+q.z*112))
    ribbon.update()

def fit_sleeves(person):
    # The cut is 63 percent of the way down the humerus. Fit the UNDERLYING
    # covered upper arm inward only inside the short sleeve. The cuffs and
    # exposed forearms keep the original surface, seams and vertex weights.
    skin=person.skin
    for side,sign in (('l',1),('r',-1)):
        bone=person.rig.data.bones['upperarm_'+side]
        upper=skin.vertex_groups['upperarm_'+side].index
        axis=(bone.tail_local-bone.head_local).normalized()
        for v in skin.data.vertices:
            if sign*v.co.x<.175:continue
            d=v.co-bone.head_local
            along=d.dot(axis)
            weight=sum(g.weight for g in v.groups if g.group==upper)
            t=along/bone.length
            strength=smooth(.16,.56,weight)*smooth(.11,.33,t)*(1-smooth(.543,.646,t))
            if strength>0:v.co-=(d-axis*along)*(.29*strength)
        # Add a small amount of sleeve ease above the folded seam.
        shirt=person.parts['fitted-coffeehouse-shirt']
        for v in shirt.data.vertices:
            if sign*v.co.x<.183:continue
            d=v.co-bone.head_local
            along=d.dot(axis)
            radial=d-axis*along
            t=along/bone.length
            if radial.length<.084:
                v.co+=radial*.084*smooth(.18,.41,t)*(1-smooth(.52,.625,t))
        shirt.data.update()
    skin.data.update()


def undercoat(person):
    # Each 7 by 11 patch closes the coiled bun below the 5 hand-laid locks.
    # Sink its smooth surface under the exposed fibres. Clump and vary each
    # successive ring along the lock, preserving its neighbours at each root.
    cap=person.parts['parting'].data
    sweep=person.parts['sweep'].data
    first=67*20+11*25
    assert len(cap.vertices)==first+96*78
    tint=person.paint('Coil shadow',(.0102,.0049,.0032),.779)
    tint['antFiberAnisotropy']=.41
    tint.node_tree.nodes['Principled BSDF'].inputs['Specular IOR Level'].default_value=.106
    cap.materials.append(tint)
    for face in cap.polygons:
        if face.vertices[0]>=first:face.material_index=len(cap.materials)-1
    for i in range(78):
        points=list(cap.vertices[first+i*96:first+(i+1)*96])
        center=sum((v.co for v in points),Vector())/96
        for v in points:v.co=center+(v.co-center)*.776
        for j in range(5):
            phase=person.r.uniform(0,tau)
            for k in range(11):
                base=(i*5+j)*55+k*5
                shift=Vector((cos(k*1.44+phase),sin(k*1.73+phase),cos(k*.75+phase)))
                wave=.79+.248*sin(k*1.386+phase)
                ring=list(sweep.vertices[base:base+5])
                middle=sum((v.co for v in ring),Vector())*.2
                for v in ring:
                    v.co=middle+(v.co-middle)*wave+shift*.00156
    cap.update()
    sweep.update()

