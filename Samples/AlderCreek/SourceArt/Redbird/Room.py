"""Author the rooms using the signed-off worktops, windows, swing paths and collisions."""
from pathlib import Path
import hashlib,sys,json
import bpy
here=Path(__file__).resolve().parent
art=here.parent
sys.path[:0]=[str(k) for k in (here,art/'SodaWorks/Breakfast',art/'SodaWorks',art,
    art/'Foxtail',art/'StreetStudy',art/'Districts',art/'Juniper')]
from Breakfast import Workshop,export_occlusion
from Finishes import Finishes
from Banquettes import furnish,renew
from Panels import Panel
from Buildings import extend
from CoachSurface import samples,arc

INPUT={'Harvest':'2e7bac503f8051b2eb61cd6848d29bc845f6e979fee841632664263c89c65dc0',
    'Redbird':'a9ed37b29502818bbf7f45931a82c00d18583684cd2b341c95db21f5482a0bb5',
    'Dressing':'588890d619ea94f55fabe97731a93bebd244d97431ed122adcd121771c5735c5',
    'FountainGoods':'78dab22e32afe8dda77f232f7913bb9199f4ca75dc7fbfa75c7966fbd93de325'}

def materials(work):
    if all(m in bpy.data.materials for m in ['Soda Scotch finish','Soda Nickel chrome']):
        f=Workshop(work)
    else:
        f=Finishes(work)
        f.work=work
        f.wine=f.plain('Burgundy edge binding',(.118,.006,.003),.39)
    f.base=f.milled('Dark plum baked enamel',(.277,.081,.066),.316,.19,117)
    f.enamel=f.milled('Raspberry porcelain enamel',(.661,.179,.139),.297,.145,237)
    f.jade=f.milled('Spruce sign enamel',(.078,.322,.307),.349,.226,367)
    f.green=f.plain('Hunter green china',(.009,.115,.083),.251)
    f.ceramic=f.plain('Ecru fired stoneware',(.834,.717,.534),.286)
    f.glow=f.palette.plain('Ivory pilot lamp',(.725,.625,.381),.245,0,(.768,.491,.151))
    f.print=f.palette.plain('Redbird lunch printing',(1,1,1),.68,double=True)
    graph=f.print.node_tree
    src=f.maps.texture(graph,work/'RedbirdPress.png',0)
    graph.links.new(src.outputs[0],graph.nodes['Principled BSDF'].inputs['Base Color'])
    def print_area(p,key,point,cols=1,rows=1):
        specs={'board':(0,0,2048,852),'selector':(0,852,1024,400),'delivery':(1024,852,1024,400),
            'pie':(0,1252,512,796),'roast':(512,1252,512,796),'menu':(1024,1252,512,796),'catsup':(1536,1252,512,796)}
        x,y,w,h=specs[key]
        i=len(p.vertices)
        for j in range(rows+1):
            p.vertices.extend(point(k/cols,j/rows) for k in range(cols+1))
        def coords(u,v):
            return (x+4+(w-8)*u/cols)/2048,1-(y+4+(h-8)*(1-v/rows))/2048
        for j in range(rows):
            for k in range(cols):
                n=i+k+(cols+1)*j
                p.face((n,n+1,n+cols+2,n+cols+1),f.print,True,
                    (coords(k,j),coords(k+1,j),coords(k+1,j+1),coords(k,j+1)))
    f.print_area=print_area
    return f

def produce(root,name,mode):
    src=root/'base/SourceArt'/('Districts' if name=='Harvest'else 'Architecture')/(name+'.blend')
    if hashlib.sha256(src.read_bytes()).hexdigest()!=INPUT[name]:raise ValueError('Use the original R18 source')
    bpy.ops.wm.open_mainfile(filepath=str(src),load_ui=False,use_scripts=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    export=bpy.data.collections['Export']
    o={ob['antId']:ob for ob in export.all_objects if 'antId'in ob}
    f=materials(root)
    if name=='Redbird':
        furnish(o,f)
        targets=['redbird.booths','redbird.tables']
        if mode!='booths':
            from Shopfront import elevations
            targets.extend(elevations(o,f))
    elif name=='FountainGoods':
        from Wallbox import service
        targets=service(o,f)
    elif name=='Harvest':
        from Griddle import serve
        targets=serve(o,f)
    elif name=='Dressing':
        from Wallbox import selectors
        targets=selectors(o,f)
    bpy.context.view_layer.update()
    if set(o)!={ob['antId']for ob in export.all_objects if 'antId'in ob}:raise ValueError('Export keys changed')
    export_occlusion([o[k] for k in targets])
    report={}
    for k in targets:
        obj=o[k]
        if len(obj.data.uv_layers)!=1 or obj.data.validate(clean_customdata=False):
            raise ValueError('Invalid mesh '+k)
        report[k]={'v':len(obj.data.vertices),'tris':len(obj.data.loop_triangles),
                   'materials':[m.name for m in obj.data.materials]}
        print(k,report[k]['v'],report[k]['tris'],flush=True)
    if name=='Redbird':
        for k,obj in o.items():
            if obj.type=='FONT':print(k,repr(obj.data.body),tuple(obj.location),tuple(obj.dimensions),obj.data.align_x,obj.data.align_y,flush=True)
    bpy.data.orphans_purge(do_recursive=True)
    out=root/'built'/src.name
    out.parent.mkdir(exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(out),compress=True,relative_remap=False)
    out.with_suffix('.report.json').write_text(json.dumps(report,indent=2))

if __name__=='__main__':
    folder,mode,*jobs=sys.argv[sys.argv.index('--')+1:]
    for group in jobs or ['Redbird','Dressing','FountainGoods','Harvest']:produce(Path(folder),group,mode)
