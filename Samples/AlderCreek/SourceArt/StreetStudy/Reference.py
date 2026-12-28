"""Offline lighting reference for the static town. Run inside Blender, after -- pass an output root and optional --dusk."""

from pathlib import Path
import sys, math, json, bpy, struct
from mathutils import Vector
import numpy as np

s = Path(__file__).resolve().parents[2]
art = s / "SourceArt"
sys.path.insert(0, str(s))

from PrepareArt import ASSETS

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.samples = 24
scene.cycles.use_denoising = True
scene.cycles.max_bounces = 6
scene.cycles.diffuse_bounces = 3
scene.cycles.glossy_bounces = 4
scene.cycles.transparent_max_bounces = 12
scene.cycles.seed = 47
scene.render.resolution_x = 1280
scene.render.resolution_y = 720
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = "PNG"
scene.view_settings.view_transform = "AgX"
scene.view_settings.exposure = 0
scene.render.use_persistent_data = True
try:
    prefs = bpy.context.preferences.addons["cycles"].preferences
    prefs.compute_device_type = "OPTIX"
    prefs.refresh_devices()
    for device in prefs.devices:
        device.use = device.type == "OPTIX"
    if any(d.use for d in prefs.devices):
        scene.cycles.device = "GPU"
except Exception as e:
    print(e)
print("Device", scene.cycles.device, flush=True)

from mathutils import Matrix
from collections import defaultdict

cameras = json.loads(Path(__file__).with_name("Cameras.json").read_bytes())
reference, walk, night = (cameras[k] for k in ("day", "tour", "dusk"))
from PrepareArt import digest

args = sys.argv[sys.argv.index("--") + 1 :]
preset = "blue-hour" if "--dusk" in args else "afternoon"
def directory_arg(prefix, fallback):
    return next((Path(k.split("=",1)[1]).resolve(strict=True) for k in args if k.startswith(prefix+"=")), fallback)
parlor = "--parlor" in args
if parlor:
    sys.path.insert(0,str(art/'SodaWorks'))
    from Views import cameras as diner_views, detail_cameras, service_cameras
    for key,(eye,subject,fov) in {**diner_views(),**detail_cameras(),**service_cameras()}.items():
        cameras["views"][key] = dict(eye=eye,target=subject,fovy=fov)
    scene.render.resolution_x=1920
    scene.render.resolution_y=1080
    if "--cpu" in args:
        scene.cycles.device="CPU"
s=directory_arg("--project",s)
overrides=directory_arg("--source-blends",None)
config = json.loads((s / "Config/Rendering.json").read_bytes())["LightingPresets"][preset]
samples = int(next((k.split("=")[1] for k in args if k.startswith("--samples=")), "36"))
scene.cycles.samples = samples
scene.view_settings.exposure = config["ExposureEV"] - 0.70
sources = {}
# Ant stores row-vector transforms with +Y along the street. Local Blender +X follows the street.
R = Matrix(((0, 1, 0, 0), (1, 0, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1)))
groups = defaultdict(dict)
for group in ASSETS:
    manifest = json.loads((s / "Content/Imported" / group / "import.antimport.json").read_bytes())
    for item in manifest["Assets"]:
        if item["Type"] == "StaticMesh":
            groups[group][item["AssetPath"]] = item["Key"].split(":", 1)[1]
byPath = {path: (g, key) for g, ms in groups.items() for path, key in ms.items()}
regions = {"Startup": (0, 0, 0)}
for reg in json.loads((s / "Config/regions.json").read_bytes())["Regions"]:
    regions[Path(reg["Scene"]).stem] = reg["Origin"]
lamps = []
placements = defaultdict(list)
for name, origin in regions.items():
    if parlor and name not in ("Startup","DinerInterior"):
        continue
    doc = json.loads((s / "Content/Scenes" / (name + ".antscene")).read_bytes())
    for actor in doc["Actors"]:
        nodes = {c["Id"]: c for c in actor["Components"]}
        props = {k: {v["Name"]: v["Value"] for v in c["Properties"]} for k, c in nodes.items()}

        def transform(key):
            if not key:
                return Matrix.Translation(Vector(origin))
            values = props[key]["RelativeTransform"]["Matrix"]
            matrix = Matrix([values[i : i + 4] for i in (0, 4, 8, 12)]).transposed()
            return transform(nodes[key]["Parent"]) @ matrix

        for key, c in nodes.items():
            row = props[key]
            if not row.get("Active", True):
                continue
            if c["Type"] in ("PointLightComponent", "SpotLightComponent"):
                lamps.append(
                    (
                        (R @ transform(key) @ R).translation,
                        row["Color"][:3],
                        row["Intensity"],
                        row.get("OuterConeAngle"),
                        row.get("InnerConeAngle"),
                        row.get("SourceRadius", 0.10),
                        row.get("SourceLength", 0.),
                    )
                )
            if c["Type"] == "StaticMeshComponent":
                if row["StaticMesh"] not in byPath:
                    raise RuntimeError(row["StaticMesh"])
                group, ident = byPath[row["StaticMesh"]]
                if ASSETS[group] != "People":
                    placements[group].append((ident, R @ transform(key) @ R))
for group, instances in placements.items():
    path = art / ASSETS[group] / (group + ".blend")
    if overrides and (overrides/path.name).is_file():
        path=overrides/path.name
    with bpy.data.libraries.load(str(path), link=False) as (orig, target):
        target.collections = ["Export"]
    available = {o["antId"]: o for o in target.collections[0].all_objects if o.type in {"MESH", "FONT"}}
    # Match the active lighting preset. Shared materials can serve many nodes.
    for material in {m for ob in available.values() for m in ob.data.materials if m is not None}:
        if material.node_tree and (shader := material.node_tree.nodes.get('Principled BSDF')):
            shader.inputs['Emission Strength'].default_value *= config.get("EmissiveScale",1.0)
            if parlor and material.get('antThinGlass') and not material.get('antVaporDensity'):
                shader.inputs['Transmission Weight'].default_value=1.
                shader.inputs['IOR'].default_value=material.get('antGlassIor',1.5)
                shader.inputs['Base Color'].default_value=(.954,.981,.975,1)
                # A single-sided schema gives Cycles an open shell. Preserve the indirect path through the pane.
                shader.inputs['Alpha'].default_value=.29
            if parlor and material.get('antVaporDensity'):
                # The runtime steam shader uses procedural coverage, never render a rectangular card.
                shader.inputs['Alpha'].default_value=0.
            if parlor and 0<material.get('antDiffuseWrap',0)<.4 and not material.get('antThinGlass'):
                shader.inputs['Subsurface Weight'].default_value=material['antDiffuseWrap']
                shader.inputs['Subsurface Scale'].default_value=.0019
    for key, matrix in instances:
        item = available[key]
        assert not item.parent
        ob = item.copy()
        scene.collection.objects.link(ob)
        ob.matrix_world = matrix @ item.matrix_basis
    print(group, len(instances), flush=True)
    sources[group] = [digest(path), len(instances)]
print("Mounted", sum(len(a) for a in placements.values()), "lamps", len(lamps), flush=True)


def lamp(name, kind, color, power, pos):
    ob = bpy.data.objects.new(name, bpy.data.lights.new(name, kind))
    scene.collection.objects.link(ob)
    ob.location = pos
    ob.data.energy = power
    ob.data.color = color
    return ob


light = lamp("Sun", "SUN", config["SunColor"], config["SunIntensity"], (0, 0, 15))
sun = config["ToSun"]
light.rotation_euler = (-Vector((sun[1], sun[0], sun[2]))).to_track_quat("-Z", "Y").to_euler()
light.data.angle = math.radians(1.5)
spots = []
for pos, color, power, outer, inner, radius, length in lamps:
    if length>0:
        ob=lamp("Work strip","AREA",color,power*4*math.pi*config["LocalLightScale"],tuple(pos))
        ob.data.shape='RECTANGLE'
        ob.data.size=length
        ob.data.size_y=2*radius
        ob.rotation_euler.z=math.pi/2
        spots.append(ob)
        continue
    ob = lamp(
        "Practical",
        "SPOT" if outer else "POINT",
        color,
        power * 4 * math.pi * config["LocalLightScale"],
        tuple(pos),
    )
    if outer:
        ob.data.spot_size = math.radians(outer * 2)
        ob.data.spot_blend = 1.0 - math.tan(math.radians(inner)) / math.tan(math.radians(outer))
    ob.data.shadow_soft_size = radius
    spots.append(ob)
world = bpy.data.worlds.new("Dome")
scene.world = world
if not world.node_tree:
    world.use_nodes = True
tree = world.node_tree
env = tree.nodes.new("ShaderNodeTexEnvironment")
with (art / "Environment" / "Dome.anttex").open("rb") as f:
    assert f.read(9) == b"ANTTEX 2\n"
    typ, num, width, height, pitch = struct.unpack("<IIIII", f.read(20))
    rgba = np.frombuffer(f.read(height * pitch), dtype="<f2").reshape(height, width, 4)[::-1].astype(np.float32)
    image = bpy.data.images.new("Original HDR sky", width=width, height=height, float_buffer=True)
    image.pixels.foreach_set(rgba.ravel())
    env.image = image
mapping = tree.nodes.new("ShaderNodeMapping")
coords = tree.nodes.new("ShaderNodeTexCoord")
mapping.inputs["Rotation"].default_value.z = math.radians(config["EnvironmentYawDegrees"] - 90)
tree.links.new(coords.outputs["Generated"], mapping.inputs[0])
tree.links.new(mapping.outputs[0], env.inputs[0])
bg = tree.nodes.get("Background")
bg.inputs[1].default_value = config["SkyIntensity"] * config["EnvironmentIntensity"]
tint = tree.nodes.new("ShaderNodeMixRGB")
tint.blend_type = "MULTIPLY"
tint.inputs[0].default_value = 1.0
tint.inputs[2].default_value = (*config["EnvironmentTint"], 1.0)
tree.links.new(env.outputs[0], tint.inputs[1])
tree.links.new(tint.outputs[0], bg.inputs[0])
cam = bpy.data.objects.new("Survey", bpy.data.cameras.new("Survey"))
cam.data.sensor_fit = "VERTICAL"
scene.collection.objects.link(cam)
scene.camera = cam


def frame(tag, eye, focus, shadows, fovy=55):
    cam.location = eye
    cam.rotation_euler = (Vector(focus) - Vector(eye)).to_track_quat("-Z", "Y").to_euler()
    cam.data.lens = cam.data.sensor_height / (2 * math.tan(math.radians(fovy) * 0.5))
    for o in spots:
        o.data.use_shadow = shadows
    scene.render.filepath = str(output / (tag + ".png"))
    print("Render", tag, flush=True)
    bpy.ops.render.render(write_still=True)
    (output / (tag + ".json")).write_text(
        json.dumps(
            dict(
                camera=eye,
                target=focus,
                fovY=fovy,
                shadows=shadows,
                source=sources,
                lights=len(spots),
                pendants=sum(1 for o in spots if o.data.type == "SPOT"),
                device=scene.cycles.device,
                samples=samples,
                exposure=scene.view_settings.exposure,
                preset=preset,
            )
        )
    )


output = Path(args[0]).resolve() / preset
output.mkdir(parents=True, exist_ok=True)
names = night if preset == "blue-hour" else reference + walk
requested = [name for name in args[1:] if not name.startswith("--")]
if requested:
    names = requested
for key in names:
    view = cameras["views"][key]
    frame(key, view["eye"], view["target"], True, view["fovy"])
