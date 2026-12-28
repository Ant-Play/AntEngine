"""Save reproducible reimport edits from the original Printworks Blender source."""

import hashlib
import json
import math
from pathlib import Path
import sys

import bpy
import numpy
from mathutils import Matrix


GATE_KEY = 'printworks.gate'
EXTRA_MATERIAL_ID = 'alder.material.authoring-proof-brass'


def sha(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def save(output, name, gate, images):
    bpy.context.view_layer.update()
    target = output / f'{name}.blend'
    bpy.ops.wm.save_as_mainfile(filepath=str(target), compress=True)
    gate.data.calc_loop_triangles()
    return {
        'source': str(target), 'sha256': sha(target), 'name': gate.name, 'identity': gate['antId'],
        'parent': gate.parent.name if gate.parent else None,
        'world_matrix': [list(row) for row in gate.matrix_world],
        'world_determinant': gate.matrix_world.to_3x3().determinant(),
        'mesh_triangles': len(gate.data.loop_triangles),
        'slots': [{'name': slot.material.name, 'identity': slot.material['antId']}
                  for slot in gate.material_slots],
        'images': images.copy(),
    }


def replace_albedo(gate, output):
    material = next(slot.material for slot in gate.material_slots if 'diamond mesh' in slot.material.name)
    nodes = material.node_tree.nodes
    node = next(node for node in nodes if node.type == 'TEX_IMAGE' and node.image.name.endswith('-Albedo'))
    old = node.image
    width, height = old.size[:]
    pixels = numpy.empty(width * height * 4, dtype=numpy.float32)
    old.pixels.foreach_get(pixels)
    rgba = pixels.reshape(-1, 4)
    original = hashlib.sha256(rgba.tobytes()).hexdigest()
    original_alpha = hashlib.sha256(rgba[:, 3].tobytes()).hexdigest()
    rgba[:, :3] *= numpy.array((.46, .81, .68), dtype=numpy.float32)
    albedo = bpy.data.images.new('Authoring proof repainted wire', width=width, height=height, alpha=True)
    albedo.colorspace_settings.name = old.colorspace_settings.name
    albedo.pixels.foreach_set(pixels)
    albedo['antId'] = old['antId']
    albedo['antVirtualTexture'] = old.get('antVirtualTexture', False)
    albedo.filepath_raw = str(output / 'repainted-wire.png')
    albedo.file_format = 'PNG'
    albedo.save()
    image_readback = bpy.data.images.load(albedo.filepath_raw, check_existing=False)
    saved = numpy.empty(width * height * 4, dtype=numpy.float32)
    image_readback.pixels.foreach_get(saved)
    packed_alpha = saved.reshape(-1, 4)[:, 3]
    assert numpy.max(numpy.abs(packed_alpha - rgba[:, 3])) <= 1 / 255 + 1e-6
    bpy.data.images.remove(image_readback)
    albedo.pack()
    node.image = albedo
    return {'identity': albedo['antId'], 'dimensions': [width, height], 'source_rgba_sha256_before': original,
            'source_rgba_sha256_after': hashlib.sha256(rgba.tobytes()).hexdigest(),
            'source_alpha_sha256': original_alpha, 'repainted_alpha_sha256': hashlib.sha256(packed_alpha.tobytes()).hexdigest(),
            'packed_png_sha256': hashlib.sha256(albedo.packed_file.data).hexdigest()}


def main():
    output = Path(sys.argv[sys.argv.index('--') + 1]).resolve()
    original_hash = sha(Path(bpy.data.filepath))
    output.mkdir(parents=True, exist_ok=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = 'NONE'
    export = bpy.data.collections['Export']
    gate = next(obj for obj in export.all_objects if obj.get('antId') == GATE_KEY)
    variants = {}
    images = {}

    rig = bpy.data.objects.new('Delivery gate mirror rig', None)
    export.objects.link(rig)
    rig.location = (1.125, .75, .25)
    rig.rotation_euler.z = math.radians(20)
    rig.scale.x = -1
    gate.parent = rig
    gate.matrix_parent_inverse = Matrix.Identity(4)
    gate.name = '04 | Rehung courtyard gate'
    gate.data.name = 'Rehung courtyard gate mesh'
    variants['hierarchy-mirror-rename'] = save(output, 'hierarchy-mirror-rename', gate, images)

    extra = bpy.data.materials.new('Authoring proof bright brass')
    extra['antId'] = EXTRA_MATERIAL_ID
    extra.diffuse_color = (.76, .48, .16, 1)
    original_slot = gate.data.polygons[0].material_index
    added_slot = len(gate.data.materials)
    gate.data.materials.append(extra)
    gate.data.polygons[0].material_index = added_slot
    variants['slot-added'] = save(output, 'slot-added', gate, images)

    gate.data.polygons[0].material_index = original_slot
    gate.data.materials.pop(index=added_slot)
    variants['slot-removed'] = save(output, 'slot-removed', gate, images)

    replacement = replace_albedo(gate, output)
    images['wire_albedo'] = replacement
    variants['texture-replaced'] = save(output, 'texture-replaced', gate, images)

    gate['antId'] = 'invalid\nprintworks.gate'
    variants['invalid-identity'] = save(output, 'invalid-identity', gate, images)

    (output / 'blender-variants.json').write_text(json.dumps({'blender': bpy.app.version_string,
        'original_source_sha256': original_hash, 'original_gate_identity': GATE_KEY, 'added_material_identity': EXTRA_MATERIAL_ID,
        'variants': variants}, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
