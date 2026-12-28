"""Edit the approved Redbird blends. Build FountainGoods first, then bake the final worktops."""
from pathlib import Path
import json
import hashlib
import sys
import bpy

here=Path(__file__).resolve().parent
art=here.parents[1]
sys.path[:0]=[str(k) for k in (here,here.parent,art,art/'StreetStudy',art/'Foxtail',art/'Districts',art/'Juniper')]
from TownMaterials import Palette
from Surface import Surfaces
from Finishes import Finishes
from Contact import decks

SOURCES={
    'Redbird':'444490c00888a46c7a6ebdaec331c2a83aa87a438ae808ac310b70f24a114ae8',
    'FountainGoods':'0489eed57f4edf1e262d9ebb1854972f8c842df4ac768c95ba227e94f465fc18'
}


class Workshop(Finishes):
    def __init__(self,work):
        self.work=work
        self.sources=json.loads((here.parent/'Sources.json').read_bytes())['assets']
        self.maps=Surfaces(work/'maps',work/'cache/breakfast')
        self.palette=Palette(self.maps.root)
        self.palette.materials.update({m.name:m for m in bpy.data.materials})
        self.black=self.plain('Vulcanised isolation pad',(.013,.012,.011),.59)
        self.ink=self.plain('Blind port',(.004,.004,.003),.72)
        self.brass=self.plain('Clear lacquer over brass',(.65,.356,.117),.272,.907)
        self.thread=self.plain('Wheat twist',(.728,.513,.284),.68)
        self.bone=self.plain('Ivory dial',(.733,.647,.444),.33)
        self.steel=bpy.data.materials['Soda Scotch finish']
        self.chrome=bpy.data.materials['Soda Nickel chrome']
        self.wine=self.plain('Burgundy edge binding',(.118,.006,.003),.39)
        self.porcelain=self.plain('Demitasse',(.812,.746,.617),.255)


def export_occlusion(objects):
    # Blender writes metallic/roughness without occlusion unless a glTF material
    # output explicitly consumes R. Require the same image and splitter used by G/B.
    node_name='glTF Material Output'
    output=bpy.data.node_groups.get(node_name)
    if output is None:
        output=bpy.data.node_groups.new(node_name,'ShaderNodeTree')
        output.interface.new_socket(name='Occlusion',in_out='INPUT',socket_type='NodeSocketFloat')
        output.nodes.new('NodeGroupInput')
        output.nodes.new('NodeGroupOutput')
    approved=set()
    for ob in objects:
        for m in ob.data.materials:
            if not m or m.name in approved or not m.node_tree:
                continue
            graph=m.node_tree
            shader=graph.nodes.get('Principled BSDF')
            if not shader:
                continue
            g,b=(shader.inputs[k].links for k in ('Roughness','Metallic'))
            if not g or not b:
                continue
            split=g[0].from_node
            if (split!=b[0].from_node or split.type!='SEPARATE_COLOR'
                or g[0].from_socket!=split.outputs[1] or b[0].from_socket!=split.outputs[2]):
                continue
            # This image stores a single grayscale roughness, replicated in RGB.
            if m.name=='Study food_lime_01 0':
                continue
            if not (m.name.startswith('Soda ') or m.name.startswith('Study ')):
                continue
            target=next((n for n in graph.nodes if n.type=='GROUP' and n.node_tree==output),None)
            if not target:
                target=graph.nodes.new('ShaderNodeGroup')
                target.node_tree=output
                target.location=(-110,-731)
            graph.links.new(split.outputs[0],target.inputs['Occlusion'])
            approved.add(m.name)
    return sorted(approved)


def produce(work,group,*,dress=True):
    source=work/'base/SourceArt/Architecture'/(group+'.blend')
    if hashlib.sha256(source.read_bytes()).hexdigest()!=SOURCES[group]:
        raise ValueError('Use the R16 production .blend as input: '+str(source))
    from Fetch import materialize
    if group=='FountainGoods':
        materialize(work/'maps',sources=here/'Sources.json')
    materialize(work/'maps',sources=here.parent/'Sources.json')
    bpy.ops.wm.open_mainfile(filepath=str(source),load_ui=False)
    bpy.context.preferences.filepaths.save_version=0
    bpy.context.preferences.filepaths.file_preview_type='NONE'
    export=bpy.data.collections['Export']
    o={ob['antId']:ob for ob in export.all_objects if 'antId' in ob}
    targets=[ob for k,ob in o.items() if k in ('redbird.counter','redbird.bar') or k.startswith('silver.counter.')]
    f=Workshop(work)
    if dress:
        from Morning import service,joinery
        (service if group=='FountainGoods' else joinery)(o,f)
    if group=='Redbird':
        decks(work,o,f,work/'built/FountainGoods.blend')
    names=export_occlusion(targets)
    bpy.context.view_layer.update()
    if len(o)!=len([ob for ob in export.all_objects if 'antId' in ob]):
        raise ValueError('Changed exported object count')
    for ob in targets:
        if len(ob.data.uv_layers)!=1 or ob.data.validate(clean_customdata=False):
            raise ValueError('Invalid mesh or UVs '+ob.name)
    out=work/'built'/(group+'.blend')
    out.parent.mkdir(exist_ok=True)
    out.with_suffix('.occlusion.json').write_text(json.dumps(names,indent=2))
    print('OC inclusion',group,len(names),flush=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(out),compress=True,relative_remap=False)


if __name__=='__main__':
    root,*groups=sys.argv[sys.argv.index('--')+1:]
    for group in groups or ('FountainGoods','Redbird'):
        produce(Path(root).resolve(),group)
