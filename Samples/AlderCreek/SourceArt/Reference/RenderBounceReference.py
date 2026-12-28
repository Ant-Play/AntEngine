"""Build and render the same offscreen bounce fixture as AntDynamicLightingProof."""

import json
import math
from pathlib import Path
import sys

import bpy
import numpy


EXTENT = 128
RECEIVER = (0.55, 0.0, 0.85)
PANEL = (1.55, 0.0, 0.15)
BLOCKER_AWAY = (1.015, 2.0, 0.65)
BLOCKER_MOVED = (1.015, 0.0, 0.65)
RED = (1.0, 0.02, 0.02)
GREEN = (0.02, 1.0, 0.02)
SUN_ENERGY = 12.0
ROI = (0.8, 0.0, 2)


def point(location):
    # Ant's view looks along +Z with +X to the right. Reflect only X so that
    # the right-handed Blender camera gives the same projection and ROI.
    x, y, z = location
    return -x, y, z


def material(name, color):
    result = bpy.data.materials.new(name)
    result.diffuse_color = (*color, 1)
    result.use_nodes = True
    nodes = result.node_tree.nodes
    nodes.clear()
    diffuse = nodes.new('ShaderNodeBsdfDiffuse')
    diffuse.name = 'Lambert Diffuse'
    diffuse.inputs['Color'].default_value = (*color, 1)
    output = nodes.new('ShaderNodeOutputMaterial')
    result.node_tree.links.new(diffuse.outputs['BSDF'], output.inputs['Surface'])
    return result


def plane(name, location, scale, color, axis='z', positive=False):
    corners = [(u * scale, v * scale) for u, v in ((-1, -1), (-1, 1), (1, 1), (1, -1))]
    vertices = [point((u, v, 0) if axis == 'z' else (0, u, v)) for u, v in corners]
    face = (3, 2, 1, 0) if not positive else (0, 1, 2, 3)
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, [], [face])
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj.location = point(location)
    obj.data.materials.append(material(name, color))
    return obj


def build_scene(samples):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = samples
    scene.cycles.use_adaptive_sampling = False
    scene.cycles.use_denoising = False
    scene.cycles.seed = 13
    scene.cycles.max_bounces = 2
    scene.cycles.diffuse_bounces = 1
    scene.cycles.glossy_bounces = 0
    scene.cycles.transmission_bounces = 0
    scene.render.resolution_x = EXTENT
    scene.render.resolution_y = EXTENT
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'OPEN_EXR'
    scene.render.image_settings.color_mode = 'RGB'
    scene.render.image_settings.color_depth = '32'
    scene.render.image_settings.exr_codec = 'ZIP'
    scene.render.threads_mode = 'FIXED'
    scene.render.threads = 8
    scene.view_settings.view_transform = 'Standard'
    scene.world = bpy.data.worlds.new('Black environment')
    scene.world.use_nodes = True
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value = 0.0

    camera_data = bpy.data.cameras.new('Ant orthographic reference')
    camera_data.type = 'ORTHO'
    camera_data.ortho_scale = 2.0
    camera_data.clip_start = .001
    camera_data.clip_end = 10.0
    camera = bpy.data.objects.new(camera_data.name, camera_data)
    scene.collection.objects.link(camera)
    camera.rotation_euler = (0.0, math.pi, 0.0)
    scene.camera = camera

    plane('White receiver', RECEIVER, .42, (1, 1, 1))
    panel = plane('Offscreen bounce panel', PANEL, .50, RED, positive=True)
    blocker = plane('Offscreen movable blocker', BLOCKER_AWAY, .65, (0, 0, 0), axis='x')
    blocker.hide_render = True

    sun_data = bpy.data.lights.new('Directional source', 'SUN')
    sun_data.energy = SUN_ENERGY
    sun_data.angle = 0.0
    sun = bpy.data.objects.new(sun_data.name, sun_data)
    scene.collection.objects.link(sun)
    return scene, panel, blocker, sun


def sample_roi(path):
    image = bpy.data.images.load(str(path), check_existing=False)
    try:
        width, height = image.size
        pixels = numpy.empty(width * height * 4, dtype=numpy.float32)
        image.pixels.foreach_get(pixels)
        rgb = pixels.reshape(height, width, 4)[::-1, :, :3]
        x, y, radius = ROI
        column = int((x + 1) * .5 * width)
        row = int((1 - y) * .5 * height)
        sample = rgb[row-radius:row+radius+1, column-radius:column+radius+1]
        return {
            'pixel_center_top_left': [column, row],
            'radius_pixels': radius,
            'mean_linear_rgb': [float(c) for c in sample.mean(axis=(0, 1))],
            'maximum_linear_rgb': [float(c) for c in sample.max(axis=(0, 1))],
            'samples_linear_rgb': sample.reshape(-1, 3).astype(float).tolist(),
        }
    finally:
        bpy.data.images.remove(image)


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    output = Path(args[0]).resolve()
    source = Path(args[1]).resolve()
    samples = int(args[2]) if len(args) > 2 else 256
    output.mkdir(parents=True, exist_ok=True)
    scene, panel, blocker, sun = build_scene(samples)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.context.preferences.filepaths.file_preview_type = 'NONE'
    bpy.ops.wm.save_as_mainfile(filepath=str(source), compress=True)
    variants = {
        'gi-offscreen-red': (RED, SUN_ENERGY, None),
        'gi-offscreen-green': (GREEN, SUN_ENERGY, None),
        'gi-light-off': (GREEN, 0.0, None),
        'gi-blocker-away': (GREEN, SUN_ENERGY, BLOCKER_AWAY),
        'gi-blocker-moved': (GREEN, SUN_ENERGY, BLOCKER_MOVED),
    }
    report = {
        'renderer': 'Blender Cycles', 'version': bpy.app.version_string, 'samples_per_pixel': samples,
        'source': source.name, 'resolution': [EXTENT, EXTENT], 'color': 'scene-linear RGB', 'variants': {},
    }
    for name, (color, energy, blocker_position) in variants.items():
        panel_material = panel.data.materials[0]
        panel_material.diffuse_color = (*color, 1)
        panel_material.node_tree.nodes['Lambert Diffuse'].inputs['Color'].default_value = (*color, 1)
        sun.data.energy = energy
        blocker.hide_render = blocker_position is None
        if blocker_position is not None:
            blocker.location = point(blocker_position)
        path = output / f'{name}.exr'
        scene.render.filepath = str(path)
        bpy.ops.render.render(write_still=True)
        report['variants'][name] = {'exr': path.name, **sample_roi(path)}
    (output / 'cycles-reference.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
