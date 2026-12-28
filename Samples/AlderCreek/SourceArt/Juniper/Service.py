"""Diner tray and dishes. Coordinates are in the bind-space carrier frame."""
import math
from math import cos,sin,pi,tau
import bpy
from mathutils import Vector
from PeopleMesh import make_object,bind_skin,tube_mesh

HOME = Vector((.003,-.417,1.1385))
TABLE = Vector((0,-.516,.8495))


def rebuild(person):
    old=person.parts['job-prop']
    materials=list(old.data.materials)
    assert len(materials)==4
    for i in (1,2):
        shader=materials[i].node_tree.nodes['Principled BSDF']
        shader.inputs['Coat Weight'].default_value=.42
        shader.inputs['Coat Roughness'].default_value=.17
    materials.extend((person.paint('Redbird cup band',(.21,.011,.006),.24),
                      person.paint('Pressed linen napkin',(.71,.62,.465),.87),
                      person.paint('Crumb',(.321,.148,.046),.82),
                      person.paint('Fine foam',(.33,.17,.062),.38)))
    s=materials[1].node_tree.nodes['Principled BSDF']
    s.inputs['Base Color'].default_value=(.497,.375,.251,1)
    s.inputs['Metallic'].default_value=.88
    s.inputs['Roughness'].default_value=.281
    vertices=[];faces=[];uvs=[];slots=[]

    def lathe(center,rings,slot,scale=(1,1,1),steps=56,rotation=0):
        base=len(vertices)
        sx,sy,sz=scale
        for r,h in rings:
            for i in range(steps):
                angle=tau*i/steps
                x,y=r*sx*cos(angle),r*sy*sin(angle)
                vertices.append((center[0]+cos(rotation)*x-sin(rotation)*y,
                    center[1]+sin(rotation)*x+cos(rotation)*y,center[2]+sz*h))
        for j in range(len(rings)-1):
            a=base+j*steps
            for i in range(steps):
                u,v=a+i,a+(i+1)%steps
                faces.append((u,v,v+steps,u+steps))
                uvs.append(((i/steps,j/(len(rings)-1)),((i+1)/steps,j/(len(rings)-1)),
                    ((i+1)/steps,(j+1)/(len(rings)-1)),(i/steps,(j+1)/(len(rings)-1))))
                slots.append(slot[j] if isinstance(slot,list) else slot)

    def wire(path,radius,mat=1,sides=9):
        verts,polys,uv,ids=tube_mesh([(list(map(Vector,path)),[radius]*len(path),mat)],sides)
        base=len(vertices)
        vertices.extend(verts);faces.extend(tuple(base+x for x in f)for f in polys)
        uvs.extend(uv);slots.extend(ids)

    def ring(x,y,z,r,thickness,mat,ratio=1,n=60):
        wire([(x+r*cos(tau*i/n),y+r*ratio*sin(tau*i/n),z)for i in range(n+1)],thickness,mat,6)

    lathe((0,0,0),[(.00008,0),(.169,0),(.182,.0017),(.191,.0041),(.198,.012),
        (.201,.019),(.2,.023),(.197,.024),(.194,.022),(.189,.012),(.181,.0068),(.00008,.0068)],
        [0,0,0,1,1,1,1,1,1,0,0],(1,.697,1),108)
    ring(0,0,.021,.201,.0018,1,.697,112)
    ring(0,0,.007,.172,.0007,1,.697,112)
    for sign in (-1,1):
        # Open brass carry ears. Fingers can support the rim as the underside
        # settles on the table without reaching through the tabletop.
        handle=[]
        for j in range(37):
            t=j/36
            open_part=smooth_arc=min(1.,max(0.,min(t,1-t)*6))
            smooth_arc=open_part*open_part*(3-2*open_part)
            handle.append((sign*(.179+.062*smooth_arc),-.061+.122*t,.016+.039*smooth_arc))
        wire(handle,.0038,1,12)
        x,y=sign*.082,.006*sign
        # Sculpted porcelain foot ring, flared lip, inset coffee with meniscus.
        lathe((x,y,.0069),[(.00009,.002),(.027,.002),(.03,0),(.036,0),(.038,.0014),
            (.064,.005),(.074,.011),(.075,.014),(.074,.0155),(.071,.015),(.06,.010),
            (.047,.006),(.037,.0054),(.034,.004),(.00009,.004)],[2]*7+[4]+[2]*6)
        lathe((x,y,.011),[(.00009,.0021),(.024,.0021),(.026,.0001),(.029,.0001),
            (.03,.003),(.031,.009),(.036,.017),(.04,.029),(.042,.044),
            (.043,.061),(.0433,.069),(.043,.071),(.0416,.0719),(.0401,.0716),(.0395,.0702),
            (.039,.059),(.038,.04),(.036,.026),(.029,.012),(.024,.009),(.00009,.009)],2)
        ring(x,y,.072,.0431,.00095,4)
        ring(x,y,.068,.043,.00041,4)
        lathe((x,y,.071),[(.0394,.0018),(.0391,.0021),(.0383,.00015),(.035,.00006),(.00003,0)],3)
        ring(x,y,.0717,.03845,.00063,7)
        for j in range(10):
            u,v=person.r.random()*tau,person.r.uniform(.0345,.038)
            r=person.r.uniform(.00032,.00097)
            lathe((x+v*cos(u),y+v*sin(u),.07123),[(r,0),(r*.76,r*.2),(.00004,r*.24)],7,steps=8)
        # Handle joins the body at two separate tangencies.
        a=-.24*sign
        path=[]
        for k in range(24):
            t=k/23;dist=.037+.029*sin(pi*t)**.77+.004*(1-t)
            path.append((x+sign*cos(a)*dist,y+sin(a)*dist,.071-.038*t+.007*sin(t*tau)))
        wire(path,.00495,2,11)
        # Nickel demitasse spoon on a folded paper napkin.
        base=y-.047
        wire([(x+sign*(.021-.093*j/15),base-.007*sin(j*pi/15),.016+.008*(j/15)**2)for j in range(16)],.0017,1,7)
        lathe((x+sign*.026,base,.014),[(.00005,0),(.0095,.0026),(.0103,.0035),(.0095,.0038),(.005,.0016),(.00005,.0009)],1,(1.55,1,1),24)
    for j in range(3):
        b=len(vertices);z=.0072+j*.0006
        for i,(x,y) in enumerate(((-.069,.074),(.067,.064),(.071,.110),(-.066,.113))):
            vertices.append((x,y,z+.0003*(i%2)))
        faces.append((b,b+1,b+2,b+3));uvs.append(((0,0),(1,0),(1,1),(0,1)));slots.append(5)
    for offset in (0,.005):
        wire([(-.051+offset,.075,.009),(-.048+offset,.112,.009)],.00092,4,5)
    for j in range(3):
        x=-.035+.033*j
        lathe((x,.09,.0092),[(.00004,.0),(.0147,.0),(.0156,.0029),(.0154,.0063),
            (.0136,.0085),(.0001,.0086)],6,(1,.79,1),23,rotation=j*.31)
        for _ in range(8):
            dx=person.r.uniform(-.009,.009);dy=person.r.uniform(-.006,.006)
            lathe((x+dx,.09+dy,.0178),[(.0011,0),(.0007,.0005),(.00004,.0006)],3,steps=6)
    tag=old['antId'];name=old.name
    person.export.objects.unlink(old)
    old.name='Replaced service prop'
    obj=make_object(name,tag,person.export,[Vector(v)+HOME for v in vertices],faces,uvs,materials,slots)
    obj.data.uv_layers.active.name=person.uv
    bind_skin(obj,person.rig,[{'service_tray':1}]*len(vertices))
    person.parts['job-prop']=obj
    print('SERVICE_GEOMETRY',len(vertices),len(faces),flush=True)

