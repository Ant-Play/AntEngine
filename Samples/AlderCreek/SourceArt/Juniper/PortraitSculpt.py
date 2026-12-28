"""Juniper portrait edits. Work from the saved Foxtail bind pose, in metres."""
from pathlib import Path
import math
from math import exp, pi, cos, sin
import bpy
from mathutils import Vector
import numpy as np
from PeopleMesh import select, Surface
from PeopleSurface import packed, normal_encode, slopes, average3, add_normal, add_roughness, roughness_rgb
from ResidentFeatures import smooth, refine_quads
from Residents import on_lids
from TownMaterials import png

MOUTH = {'Nora':.062,'June':.064,'Tess':.066}


def chart(person):
    """34 mm frontal iris chart. Catch lights come exclusively from the scene."""
    name = person.name
    side = 1024
    xs,zs = np.meshgrid(*[np.linspace(-17,17,side,dtype=np.float32)]*2)
    r = np.hypot(xs,zs)
    theta = np.arctan2(zs,xs)
    rng = np.random.default_rng(person.seed + 117)
    radius, white, pigment, pupil = {
        'Nora':(5.91,(.182,.156,.134),(.108,.039,.014),2.87),
        'June':(5.83,(.259,.218,.195),(.105,.065,.034),2.28),
        'Tess':(5.99,(.302,.282,.245),(.081,.134,.112),2.32)
    }[name]
    def radial(n, scale=1):
        q=(theta/(2*pi)+.5+.002*np.sin(17*theta+.71*r))*n
        bands=rng.uniform(-1,1,n)
        j=np.floor(q).astype(int)
        return (bands[j%n]+(bands[(j+1)%n]-bands[j%n])*(q-j))*scale
    knots = radial(49,.45)+radial(145,.36)+radial(264,.38)+radial(820,.16)
    fibres=1+knots+.13*np.sin(theta*103+r*.39+np.sin(4*theta))
    bark = np.exp(-((r-3.2-.19*np.sin(7*theta)-.087*knots)/.31)**2)
    grooves = 1-.16*np.cos(r*18+.8*np.sin(theta*14))*np.clip((r-4.4)*2,0,1)
    c=np.array(pigment)*(fibres*grooves)[:,:,None]
    c += bark[:,:,None]*np.array([.093,.044,.007])
    c *= (1-.86*np.clip((r-radius+.86)/.79,0,1))[:,:,None]
    iris=np.clip((r-pupil+.1)/.21,0,1)[:,:,None]
    c = c*iris + np.array([.002,.0014,.0011])*(1-iris)
    edge = np.clip((r-radius-.1)/5.5,0,1)
    veins = np.exp(-np.abs(18*np.sin(27*theta+2.2*np.sin(r*1.31+2*theta)+.45*r)))
    sclera = np.array(white)*(1-edge[:,:,None]*np.array([.36,.62,.62]))
    sclera *= 1-(veins*edge)[:,:,None]*[.063,.37,.32]
    transition = np.clip((r-radius+.12)/.28,0,1)[:,:,None]
    c = c*(1-transition)+sclera*transition
    # A light-absorbing band beneath the upper lid and a softer occlusion at the sides.
    c *= (.97-.46*np.clip((zs+1.12)/4.6,0,1)-.135*edge)[:,:,None]
    out=person.work/(name+'-stroma.png')
    png(out,np.round(255*np.clip(1.055*np.maximum(.0001,c)**(1/2.4)-.055,0,1)).astype(np.uint8))
    tex=bpy.data.images.load(str(out),check_existing=False)
    tex['antId']=person.stable+'.corneal-pigment'
    tex.pack()
    tex.filepath_raw='//textures/'+out.name
    return tex


def ocular(person):
    eyes=person.parts['eyeballs']
    mat=eyes.data.materials[0]
    mat['antIrisDepth']=.72
    tree=mat.node_tree
    tex=next(n for n in tree.nodes if n.type=='TEX_IMAGE')
    if 'antId' in tex.image:del tex.image['antId']
    tex.image=chart(person)
    shader=tree.nodes.get('Principled BSDF')
    shader.inputs['Coat Weight'].default_value=.97
    shader.inputs['Coat Roughness'].default_value=.104
    shader.inputs['Roughness'].default_value=.232
    shader.inputs['Specular IOR Level'].default_value=.34
    depth={'Nora':.00674,'June':.00606,'Tess':.00739}[person.name]
    # Refine the corneal dome, tapering the curvature into the limbus.
    refine_quads(eyes)
    for v in eyes.data.vertices:
        c=person.centers['l' if v.co.x>0 else 'r']
        q=v.co-c
        radius=math.hypot(q.x,q.z)
        if q.y<-.001 and radius<.0081:
            a=1-smooth(.0042,.0081,radius)
            apical=c.y-depth-.00034+.0108-math.sqrt(.0108**2-radius**2)
            v.co.y=v.co.y*(1-a)+apical*a
    uv=eyes.data.uv_layers.active.data
    for j,loop in enumerate(eyes.data.loops):
        p=eyes.data.vertices[loop.vertex_index].co
        sign=1 if p.x>0 else -1
        c=person.centers['l' if sign>0 else 'r']
        uv[j].uv=(.5+(p.x-c.x+sign*.00018)/.034,.5+(p.z-c.z+.00032)/.034)
    eyes.data.update()
    skin=person.skin
    warm={'Nora':(.11,.038,.026),'June':(.226,.086,.062),'Tess':(.288,.103,.081)}[person.name]
    moist=person.paint('Waterline glaze',warm,.285)
    moist.node_tree.nodes['Principled BSDF'].inputs['Coat Weight'].default_value=.65
    line=person.paint('Lid root',tuple(a*.19 for a in warm),.56)
    crease=person.paint('Tarsal fold',tuple(a*.65 for a in warm),.62)
    lens=Surface(eyes)
    face=Surface(skin)
    for hand,center in person.centers.items():
        sign=1 if hand=='l' else -1
        contour=[]
        for i in range(-79,80):
            u=center.x+i*.00018*sign
            pts=[p for j in range(-42,45) if (p:=on_lids(lens,face,u,center.z+j*.00016))is not None]
            if len(pts)>=4:contour.append((pts[0],pts[-1]))
        if len(contour)<76:raise ValueError((person.name,hand,len(contour)))
        print('APERTURE',hand,'samples',len(contour),'height',max(b.z-a.z for a,b in contour),flush=True)
        for upper in (0,1):
            path=[sum((t[upper]for t in contour[i-2:i+3]),Vector())*.2 for i in range(2,len(contour)-2)]
            inner=[]; outer=[]; fold=[]
            for i,p in enumerate(path):
                t=i/(len(path)-1)
                fullness=sin(pi*t)**.45
                edge=Vector((0,-.000175, (.00020 if upper else -.00016)*fullness))
                inner.append(p+edge)
                outer.append(p+edge+Vector((0,.000045, (.00029 if upper else -.00022)*fullness)))
                if upper and .12<t<.98:
                    try:fold.append(face.front(p.x,p.z+.00285+.00062*fullness,.000028))
                    except ValueError:pass
            radii=[(.000056+.000185*sin(pi*i/(len(path)-1))**.5) for i in range(len(path))]
            def anchor(p):
                ratio=.98*(1-smooth(.009,.017,abs(p.x-center.x))) if upper else 0
                return {'head':1-ratio,'blink_'+hand:ratio}
            person.strokes(('Lid crest 'if upper else 'Lower wet margin ')+hand,
                [(inner,radii,0),(outer,[v*.91 for v in radii],1)],
                [line,moist]if upper else [moist,crease],anchor,7)
            if len(fold)>35:
                person.strokes('Upper lid crease '+hand,[(fold,
                    [.000018+.000078*sin(pi*i/(len(fold)-1)) for i in range(len(fold))],0)],[crease],'head',5)


def sculpt(person):
    skin=person.skin
    eye=person.centers['l']
    name=person.name
    # Work in anatomical coordinates relative to the centre of the eye pair.
    for v in skin.data.vertices:
        p=v.co
        x,h=abs(p.x),p.z-eye.z
        if x>.086 or not -.128<h<.075 or p.y>eye.y+.028:continue
        face=(1-smooth(eye.y+.0005,eye.y+.028,p.y))
        def bell(dx,dz,sx,sz):
            return exp(-((x-dx)/sx)**2-((h-dz)/sz)**2)*face
        # Orbital rim, malar pad, smile fold, chin and softly defined philtrum.
        pad=bell(.043,-.024,.018,.013)
        socket=bell(eye.x,-.009,.013,.004)
        middle=h+MOUTH[name]
        crease=bell(.020-.26*(middle-.01),-.052,.0027,.014)
        p.y+=.00033*socket-.00184*pad+.00038*crease
        p.y+=.00041*bell(0,-.049,.0022,.005)-.00031*bell(.004,-.049,.0019,.006)
        p.y-=.00046*bell(.007,-.085,.016,.013)
        p.z+=.00116*bell(.021,-MOUTH[name],.009,.006)+.00051*pad
        p.x+=math.copysign(.00079*bell(.023,-MOUTH[name],.008,.008),p.x)
        # Relax just the white scleral sliver below the lower lid.
        lower=bell(eye.x,-.0041,.010,.0017)
        p.z+=.00043*lower
        p.y-=.000235*lower
    skin.data.update()
    ocular(person)


def complexion(person):
    mat=person.skin.data.materials[0]
    mat["antDiffuseWrap"]=.259
    shader=mat.node_tree.nodes.get('Principled BSDF')
    shader.inputs['Specular IOR Level'].default_value=.317
    chart_size=2048
    mesh=person.skin.data
    rng=np.random.default_rng(person.seed+781)
    noise=rng.normal(0,1,(chart_size,chart_size)).astype(np.float32)
    fine=average3(noise,1)
    mid=average3(average3(fine,2),3)
    fold=np.zeros_like(noise)
    pores=np.maximum(0,-noise-1.25)**1.7
    micro=.092*fine+.224*mid-.104*average3(pores,1)-.022*pores
    rough=.604+.0225*noise+.055*fine+.14*mid
    mesh.calc_loop_triangles()
    uv=mesh.uv_layers.active.data
    eye=person.centers['l']
    mouth=MOUTH[person.name]
    for tri in mesh.loop_triangles:
        p=mesh.vertices[tri.vertices[0]].co
        if abs(p.x)>.091 or p.y>eye.y+.045 or not -.134<p.z-eye.z<.084:continue
        a,b,c=np.array([tuple(uv[i].uv) for i in tri.loops])*chart_size
        xs,ys=np.maximum(np.floor(np.minimum(a,np.minimum(b,c))-.5),0).astype(int)
        xe,ye=np.minimum(np.ceil(np.maximum(a,np.maximum(b,c))+.5),chart_size).astype(int)
        dx,dy=b-a,c-a
        det=dx[0]*dy[1]-dx[1]*dy[0]
        if abs(det)<1e-9 or xs>=xe or ys>=ye:continue
        y,x=np.ogrid[ys:ye,xs:xe]
        px,py=x+.5-a[0],y+.5-a[1]
        u=(px*dy[1]-py*dy[0])/det
        v=(py*dx[0]-px*dx[1])/det
        inside=(u>=0)&(v>=0)&(u+v<=1)
        if not inside.any():continue
        aa,bb,cc=np.array([tuple(mesh.vertices[j].co) for j in tri.vertices])
        points=aa+(bb-aa)*u[inside,None]+(cc-aa)*v[inside,None]
        x=np.abs(points[:,0]);h=points[:,2]-eye.z
        def mask(cx,cz,sx,sz):return np.exp(-((x-cx)/sx)**2-((h-cz)/sz)**2)
        nose=mask(0,-.021,.013,.026)
        lid=mask(eye.x,.006,.016,.007)
        brow=mask(.021,.03,.034,.015)
        lip=np.exp(-(x/.024)**4-((h+mouth-.002*(x/.023)**2)/.0063)**2)
        lip_folds=np.sin(points[:,0]*4100+np.cos(231*h)+np.sin(points[:,0]*960))
        cheek=mask(.039,-.024,.016,.022)
        edge=h+.0085+.004*np.sin(np.pi*(x-.022)/.029)
        orbital=np.exp(-((x-eye.x)/.016)**4-(edge/.00083)**2)
        detail=fold[ys:ye,xs:xe]
        detail[inside]=.048*lip_folds*lip-.119*orbital
        value=rough[ys:ye,xs:xe]
        value[inside]-=.154*nose+.113*lid+.074*brow+.233*lip+.043*cheek
        pores_strength=micro[ys:ye,xs:xe]
        pores_strength[inside]*=1+.34*nose+.33*cheek-.42*lip-.28*lid
    for tex in mat.node_tree.nodes:
        if tex.type=='TEX_IMAGE' and tex.image and tex.image.get('antId') in (
             person.stable+'.surface-skin-roughness',person.stable+'.surface-skin-normal'):
            del tex.image['antId']
    vector=normal_encode(slopes(micro+.54*fold,.095,.151))
    add_normal(mat,packed(person.work,person.name,'Pores','skin-normal',vector),.475)
    add_roughness(mat,packed(person.work,person.name,'Sebum','skin-roughness',roughness_rgb(np.clip(rough,.32,.78))))


def fibres(person):
    # The tube meshes use U across each lock and V along the shaft.
    hair_colors={'Nora':(.033,.013,.008),'June':(.059,.031,.011),'Tess':(.134,.058,.019)}
    for key in ('sweep','hair-fibers','parting','temple-flyaways','shaped-alpha-hair-cards','brow-grain'):
        if key not in person.parts:continue
        for m in person.parts[key].data.materials:
            strand=key not in ('parting','shaped-alpha-hair-cards')
            m['antFiberAnisotropy']=.78 if strand else .51
            shader=m.node_tree.nodes['Principled BSDF']
            shader.inputs['Specular IOR Level'].default_value=.285 if strand else .212
            rough=shader.inputs['Roughness']
            if not rough.is_linked:rough.default_value=.491 if strand else .575
    # Short curls have surface-conforming roots. The bent tips leave the skin
    # at different heights, without reproducing the straight hair-card boundary.
    face=Surface(person.skin);color=hair_colors[person.name]
    m=person.paint('Baby hair',color,.59)
    m['antFiberAnisotropy']=.79
    curves=[]
    for side in ('l','r'):
        sign=1 if side=='l' else -1
        center=person.centers[side]
        for i in range(69):
            t=i/68
            x=sign*(.065-.016*t+.0008*person.r.uniform(-1,1))
            z=center.z+.007+.034*t+person.r.uniform(-.0009,.0009)
            length=person.r.uniform(.0028,.0098)
            path=[]
            for k in range(9):
                q=k/8
                try:
                    pt=face.front(x+sign*length*(q*.43-.13*sin(q*4)),z+length*(q-.05*sin(q*6)),0)
                except ValueError:break
                pt.y-=.00011+.00053*sin(q*pi)+.00058*q
                path.append(pt)
            if len(path)==9 and (path[0]-path[-1]).length<.017:
                curves.append((path,[.000082*(1-.85*k/8)for k in range(9)],0))
    person.strokes('Edge curls',curves,[m],'head',4)
    # Vary the weave and rim thickness of the original hair ribbon.
    if person.name=='Nora':
        cloth=person.parts['hairdress']
        m=cloth.data.materials[0]
        shader=m.node_tree.nodes['Principled BSDF']
        shader.inputs['Base Color'].default_value=(.335,.036,.026,1)
        m['antFabricSheen']=.39
        x,y=np.meshgrid(*[np.linspace(0,2*pi,512,dtype=np.float32)]*2)
        weave=.25*np.cos(127*x)*np.cos(163*y)+.09*np.cos(27*x+2*np.sin(y*4))+.27*np.cos(y*16)
        add_normal(m,packed(person.work,person.name,'Woven cotton','cotton-weave',
            normal_encode(slopes(weave,.152,.224))),.46)
        for v in cloth.data.vertices:
            p=v.co
            relative=p.z-person.centers['l'].z
            if p.y<-.10 and .033<relative<.106:
                p.y+=.00076*sin(143*p.x+54*relative)+.00024*sin(371*p.x-183*relative)
                p.z+=.0011*sin(47*p.x+1.75)+.00066*sin(108*p.x+15*p.y)
        cloth.data.update()
    from Strands import groom,tailoring
    groom(person)
    tailoring(person)
