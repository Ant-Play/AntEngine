"""Non-destructive district art pass. Read three original Blender libraries, write to a separate project."""
import sys,hashlib,math,json
from pathlib import Path
from random import Random
import bpy,numpy as np
from mathutils import Vector
here=Path(__file__).resolve().parent
sys.path[:0]=[str(here),str(here.parent/'StreetStudy'),str(here.parent)]
from TownMaterials import png,tile_noise
from Surface import Surfaces,packed,norm
from Boughs import fir,alder
base,raw,*groups=sys.argv[sys.argv.index('--')+1:]
base=Path(base).resolve()
raw=Path(raw).resolve()
cache=base/'maps'
target=base/'Project/SourceArt/Districts'
for p in [target,cache]:p.mkdir(exist_ok=True,parents=True)
def signature(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def panel_material(surfaces,m,images,cutoff,wrap):
    # Preserve the old texture key so scene references, overrides and import seeds remain valid.
    old=next(t for t in m.node_tree.nodes if t.type=='TEX_IMAGE')
    key=old.image['antId']
    if key.startswith('watershed.'):raise ValueError('Use an unmodified input library')
    m.node_tree.nodes.remove(old)
    surfaces.apply(m,None,files=images,mask=True)
    surfaces.images[images[0]]['antId']=key
    p=m.node_tree.nodes.get('Principled BSDF')
    p.inputs['Alpha'].links[0].from_node.inputs[1].default_value=cutoff
    m['antDiffuseWrap']=wrap
    for n in m.node_tree.nodes:
        if n.type=='NORMAL_MAP':n.inputs['Strength'].default_value=.756
    m['antWatershed']=1
def load_chart(kind):
    name={'spruce':'silver-fir','alder':'creek-alder'}[kind]
    charts=[cache/(name+'-'+suffix+'.png') for suffix in ('color','normal','orm')]
    if not all(f.is_file() for f in charts):
        if kind=='spruce':fir(cache,raw)
        else:alder(cache)
    return charts
if groups==['charts']:
    fir(cache,raw);alder(cache)
    groups=[]

def refine_whorls(ob,slot):
    """Read the original paired quads, retaining trunk centres and independent gust coordinates."""
    import bmesh
    bm=bmesh.new()
    bm.from_mesh(ob.data)
    tex=bm.loops.layers.uv.active
    source=[f for f in bm.faces if f.material_index==slot]
    if not source:
        bm.free()
        return (0,0)
    if len(source)%2 or any(len(f.verts)!=4 for f in source):raise ValueError(ob.name)
    gen=Random(ob['antId'])
    step=0
    for a,b in zip(source[::2],source[1::2]):
        # The two halves share UVs but not vertices. Recover their original bend.
        P,Q,S,R=[v.co.copy() for v in a.verts]
        R2,S2,V,U=[v.co.copy() for v in b.verts]
        if (R2-R).length>1e-4 or (S2-S).length>1e-4:raise ValueError(ob.name)
        root=(P+Q)*.5
        mid=(R+S)*.5
        tip=(U+V)*.5
        z=ob.matrix_world@root
        length=(tip-root).length
        if not math.isfinite(length) or length<=1e-6:raise ValueError((ob.name,length))
        if z.z>7.3 or z.x < -24 or z.x>40 or abs(z.y)>34 or length<.61:continue
        if gen.random()<.18:continue
        tangent=(tip-root).normalized()
        width=(Q-P).normalized()
        lift=width.cross(tangent).normalized()
        # Non-coplanar daughter shoots attach at the branch spine and have their own local tip UV.
        for k in range(2 if length>.95 else 1):
            t=gen.uniform(.238,.494)+.157*k
            start=root.lerp(mid,min(1,t*2))if t<=.5 else mid.lerp(tip,t*2-1)
            start+=width*(.025*length*math.sin(math.pi*t))
            lateral=(-1 if k==0 else 1)*gen.uniform(.39,.84)
            dr=(tangent*.69+width*lateral+lift*gen.uniform(.22,.65)).normalized()
            reach=length*gen.uniform(.246,.414)
            side=(dr.cross(lift+width*gen.uniform(-.9,.9))).normalized()*reach*.393
            if side.length<.001:continue
            end=start+dr*reach
            ps=[start-side,start+side,end+side*.686,end-side*.686]
            f=bm.faces.new([bm.verts.new(v) for v in ps])
            f.material_index=slot
            for loop,uv in zip(f.loops,[(0.,0.),(1.,0.),(1.,1.),(0.,1.)]):loop[tex].uv=uv
            step+=1
    bm.normal_update()
    bm.to_mesh(ob.data);bm.free();ob.data.update()
    return len(source)//2,step

def layers_from_hillside():
    names=['Cedar soil and swept leaves','Hillside dry foothill grass']
    with bpy.data.libraries.load(str(base/'input/Hillside.blend'),link=False) as (data,target):
        assert set(names)<=set(data.materials)
        target.materials=names
    def values(im):
        size=im.size[0]
        assert im.size[1]==size and size in (2048,4096)
        v=np.empty((size,size,4),dtype='f')
        im.pixels.foreach_get(v.ravel())
        if size==4096:v=v.reshape(2048,2,2048,2,4).mean(axis=(1,3))
        return v[:,:,:3].copy()
    layers=[]
    for m in target.materials:
        nodes=[n.image for n in m.node_tree.nodes if n.type=='TEX_IMAGE']
        def get(suffix):
            [im]=[i for i in nodes if i['antId'].endswith(suffix)]
            return values(im)
        layers.append((get('Albedo'),get('Normal'),get('ORM')))
    return layers

def verges():
    """Blend the two authored hillside surfaces into a tile. Keep the collision grid untouched."""
    size=2048
    paths=[cache/('bank-'+tag+'.png')for tag in ('color','normal','orm')]
    if all(p.exists()for p in paths):return paths
    rng=np.random.default_rng(76142)
    dry,green=layers_from_hillside()
    coarse=tile_noise(size,5,4,rng)
    pockets=.42*tile_noise(size,17,21,rng)+.194*tile_noise(size,51,48,rng)
    t=np.clip((coarse+pockets+.29)*1.446,0.,1.)
    t=(t*t*(3.-2.*t))[:,:,None]
    def patch(im,repeat):
        idx=np.arange(size)*repeat%size
        return im[idx[:,None],idx]
    # Pull both materials into the same dry summer palette. Blender returns linear values here.
    def balance(c,target):
        return c*(np.asarray(target,dtype='f')/np.maximum(.01,c.mean(axis=(0,1))))[None,None,:]
    a=balance(patch(dry[0],2),(.134,.094,.055))
    b=balance(patch(green[0],3),(.206,.192,.098))
    albedo=(a+(b-a)*t)*(.973+.076*tile_noise(size,9,9,rng))[:,:,None]
    encoded=np.where(albedo<=.0031308,12.92*albedo,1.055*np.maximum(0.,albedo)**(1/2.4)-.055)
    normal=norm(patch(dry[1],2)*(1.-t)+patch(green[1],3)*t,.672)
    orm=patch(dry[2],2)*(1.-t)+patch(green[2],3)*t
    orm[:,:,0]=.19+.81*orm[:,:,0]
    orm[:,:,1]=np.clip(orm[:,:,1],.59,.98)
    orm[:,:,2]=0.
    for path,buf in zip(paths,(encoded,normal,orm)):png(path,packed(buf))
    return paths

def banks(surfaces):
    ob=next(o for o in bpy.data.collections['Export'].all_objects if o.get('antId')=='district.horizon.foothills')
    m=ob.data.materials[0]
    old=next(n for n in m.node_tree.nodes if n.type=='TEX_IMAGE')
    key=old.image['antId']
    m.node_tree.nodes.remove(old)
    charts=verges()
    surfaces.apply(m,None,files=charts,vt=True)
    surfaces.images[charts[0]]['antId']=key
    uv=ob.data.uv_layers.active
    for l in ob.data.loops:
        x,y,z=ob.matrix_world@ob.data.vertices[l.vertex_index].co
        uv.data[l.index].uv=((x*.932+y*.362)/10.83,(y*.932-x*.362)/10.83)
    ob.data.update()

def rebuild(group):
    src=base/'input'/(group+'.blend')
    dst=target/src.name
    bpy.ops.wm.open_mainfile(filepath=str(src),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    surfaces=Surfaces(raw,cache)
    if any('antWatershed' in m for m in bpy.data.materials):raise ValueError('Already revised')
    before=sorted(o['antId']for o in bpy.data.collections['Export'].all_objects if o.type=='MESH')
    stats={}
    if group!='PublicRealm':
        spruce=bpy.data.materials['Sierra spruce bough']
        panel_material(surfaces,spruce,load_chart('spruce'),.395,.392)
        for ob in bpy.data.collections['Export'].all_objects:
            if ob.type!='MESH' or spruce.name not in ob.data.materials:continue
            stats[ob['antId']]=refine_whorls(ob,ob.data.materials.find(spruce.name))
    if group=='MainStreet':
        surfaces.apply(bpy.data.materials['Forest bark'],'bark',(.623,.541,.432))
    if group in ('Hillside','PublicRealm'):
        panel_material(surfaces,bpy.data.materials['Alder street branch leaf spray'],load_chart('alder'),.435,.32)
    if group=='PublicRealm':banks(surfaces)
    bpy.data.orphans_purge(do_recursive=True)
    after=sorted(o['antId']for o in bpy.data.collections['Export'].all_objects if o.type=='MESH')
    assert before==after and len(set(after))==len(after)
    bpy.ops.wm.save_as_mainfile(filepath=str(dst),compress=True,relative_remap=False)
    report=dict(source=signature(src),output=signature(dst),staticMeshIds=after,boughs=stats,
        sourceFans=sum(x[0]for x in stats.values()),sideShoots=sum(x[1]for x in stats.values()))
    (base/(group+'-author.json')).write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(group,len(after),report['sourceFans'],report['sideShoots'],flush=True)
for group in groups:rebuild(group)
