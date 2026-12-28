"""Freeze opaque Redbird meshes for the independent D3D12 light-visibility experiment.
Run using Blender in background mode. The output path follows --.
"""
from pathlib import Path
from hashlib import sha256
import bpy
import json
import numpy as np
from mathutils import Matrix
import sys

sample = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(sample))
from PrepareArt import ASSETS, digest, write_json

result = Path(sys.argv[sys.argv.index('--') + 1]).resolve()
result.mkdir(exist_ok=True, parents=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
source = sample / 'Content/Scenes/DinerInterior.antscene'
document = json.loads(source.read_bytes())
room = next(a for a in document['Actors'] if a['Label'] == 'Redbird counter and dining room')
assets = {v['Value']: c for c in room['Components'] for v in c['Properties']
          if c['Type'] == 'StaticMeshComponent' and v['Name'] == 'StaticMesh'}
nodes = {c['Id']: c for c in room['Components']}
flip = Matrix(((0,1,0,0), (1,0,0,0), (0,0,1,0), (0,0,0,1)))


def model(key):
    if not key:
        return Matrix.Identity(4)
    node = nodes[key]
    m = next(i['Value']['Matrix'] for i in node['Properties'] if i['Name'] == 'RelativeTransform')
    return model(node['Parent']) @ Matrix([m[i:i+4] for i in (0,4,8,12)]).transposed()


objects = []
sources = {}
for group in ('Dressing', 'FountainGoods', 'Redbird', 'Harvest'):
    base = sample / 'Content/Imported' / group
    rows = json.loads((base / 'import.antimport.json').read_bytes())['Assets']
    blend = sample / 'SourceArt' / ASSETS[group] / (group + '.blend')
    with bpy.data.libraries.load(str(blend), link=False) as (available, selected):
        selected.collections = ['Export']
    table = {obj['antId']: obj for obj in selected.collections[0].all_objects if 'antId' in obj}
    for item in rows:
        if item['Type'] != 'StaticMesh' or item['AssetPath'] not in assets:
            continue
        key = item['Key'].split(':',1)[1]
        obj = table[key].copy()
        assert not obj.parent
        scene.collection.objects.link(obj)
        obj.matrix_world = flip @ model(assets[item['AssetPath']]['Id']) @ flip @ obj.matrix_basis
        objects.append((key, obj))
    sources[group] = digest(blend)

assert len(objects) == len(assets)
graph = bpy.context.evaluated_depsgraph_get()
vertices, indices = [], []
count = 0
meshes = {}
for key, obj in objects:
    instance = obj.evaluated_get(graph)
    mesh = instance.to_mesh()
    try:
        mesh.calc_loop_triangles()
        v = np.empty((len(mesh.vertices), 3), dtype=np.float32)
        idx = np.empty((len(mesh.loop_triangles), 3), dtype=np.uint32)
        mesh.vertices.foreach_get("co", v.ravel())
        mesh.loop_triangles.foreach_get("vertices", idx.ravel())
        world = np.array(instance.matrix_world,dtype=np.float32)
        v = v @ world[:3,:3].T + world[:3,3]
        assert np.isfinite(v).all() and idx.max() < len(v)
        vertices.append(v)
        indices.append(idx + count)
        count += len(v)
        meshes[key] = len(idx)
    finally:
        instance.to_mesh_clear()
v = np.concatenate(vertices).astype('<f4')
i = np.concatenate(indices).astype('<u4')
v.tofile(result / 'vertices.bin')
i.tofile(result / 'indices.bin')
write_json(result / 'study.json',dict(scene=digest(source), actor=room['Id'], sources=sources, meshes=meshes,
    triangles=len(i), vertices=len(v), bounds=[v.min(axis=0).tolist(),v.max(axis=0).tolist()],
    geometry=[digest(result/'vertices.bin'),digest(result/'indices.bin')]))
print('REDBIRD_VISIBILITY', len(objects), len(v), len(i), flush=True)
