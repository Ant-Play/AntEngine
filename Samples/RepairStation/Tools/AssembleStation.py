"""Import Repair Station's DCC models and assemble its two authored scenes."""

import argparse
import json
import math
import os
import shutil
import subprocess
import sys
import uuid
from dataclasses import dataclass
from pathlib import Path

SAMPLE = Path(__file__).resolve().parents[1]
DESCRIPTOR = "RepairStation.antproject"


def stable_id(key):
    return str(uuid.uuid5(uuid.NAMESPACE_URL, "ant://repair-station/" + key))


def prop(name, kind, value):
    return {"Name": name, "Type": kind, "Value": value}


def transform(location=(0, 0, 0), yaw=0, scale=(1, 1, 1), pitch=0, camera=False):
    a, b = math.radians(yaw), math.radians(pitch)
    # Scale followed by pitch/yaw in Ant's row-vector, Z-up coordinate system.
    rows = [
        (math.cos(b) * math.cos(a), math.cos(b) * math.sin(a), -math.sin(b)),
        (-math.sin(a), math.cos(a), 0),
        (math.sin(b) * math.cos(a), math.sin(b) * math.sin(a), math.cos(b)),
    ]
    if camera:
        # Match the first-person runtime camera basis. Camera +Z faces world +X.
        rows = [rows[1], rows[2], rows[0]]
    matrix = [
        value
        for row, multiplier in zip(rows, scale)
        for value in (*[round(entry * multiplier, 12) for entry in row], 0)
    ]
    return prop("RelativeTransform", "Transform", {"Matrix": [*matrix, *location, 1]})


@dataclass(frozen=True)
class Room:
    name: str
    path: str
    end: float
    width: float
    height: float
    bay_min: float
    bay_max: float
    bay_width: float
    part: float
    door: float
    checkpoint: float
    exit: float

    @property
    def scene_id(self):
        return stable_id("scene/" + self.name)


ROOMS = (
    Room("arrival", "Arrival", 30, 3.0, 3.14, 3.45, 11.54, 5.15, 6, 13, 19, 27),
    Room("turbine", "Turbine", 39, 4.15, 4.68, 22, 34, 6.65, 7, 18, 24, 36),
)
START_X = -3


class Scene:
    def __init__(self, room, assets):
        self.room = room
        self.assets = assets
        self.actors = {}
        self.components = []
        self.colliders = []
        self.panels = {}

    def actor(self, key, label, location, component="SceneComponent", properties=(), **orientation):
        if key in self.actors:
            raise ValueError("Duplicate actor " + key)
        qualified = self.room.name + "/" + key
        actor_id = stable_id(qualified)
        root_id = stable_id(qualified + "/root")
        root = self.component(
            component, root_id, actor_id, None, 0, location, properties, **orientation
        )
        self.actors[key] = {
            "Id": actor_id,
            "Label": label,
            "Type": "Actor",
            "RootComponent": root_id,
            "Properties": [prop("DebugLabel", "String", label)],
            "Components": [root],
        }
        return actor_id

    def component(
        self, name, identifier, owner, parent, order, location, properties, **orientation
    ):
        self.components.append(identifier)
        return {
            "Id": identifier,
            "Owner": owner,
            "Parent": parent,
            "SiblingOrder": order,
            "Type": name,
            "Properties": [
                prop("Active", "Bool", True),
                transform(location, **orientation),
                *properties,
            ],
        }

    def mesh_props(self, key, material):
        return [
            prop("StaticMesh", "AssetReference", self.assets.get("mesh:" + key)),
            prop(
                "Material",
                "AssetReference",
                self.assets.get("material:" + material) if material else None,
            ),
            prop("MaterialBaseColor", "LinearColor", [1, 1, 1, 1]),
        ]

    def mesh(self, key, label, model, location, *, material=None, **orientation):
        return self.actor(
            key,
            label,
            location,
            "StaticMeshComponent",
            self.mesh_props(model, material),
            **orientation,
        )

    def append_mesh(self, actor, key, model, location, *, material=None, **orientation):
        base = self.actors[actor]
        component = self.component(
            "StaticMeshComponent",
            stable_id(self.room.name + "/" + actor + "/" + key),
            base["Id"],
            base["RootComponent"],
            len(base["Components"]) - 1,
            location,
            self.mesh_props(model, material),
            **orientation,
        )
        base["Components"].append(component)

    def block(self, key, half_extents, center=(0, 0, 0)):
        self.colliders.append(
            {
                "actor": self.actors[key]["Id"],
                "kind": "block",
                "center": center,
                "halfExtents": half_extents,
                "key": self.room.name + "/" + key,
            }
        )

    def light(self, key, label, location, color, intensity, reach, *, spot=False, **orientation):
        properties = [
            prop("Enabled", "Bool", True),
            prop("Color", "LinearColor", [*color, 1]),
            prop("Intensity", "Float", intensity),
            prop("Range", "Float", reach),
        ]
        if spot:
            properties.extend(
                (prop("InnerConeAngle", "Float", 18), prop("OuterConeAngle", "Float", 38))
            )
        self.actor(
            key,
            label,
            location,
            "SpotLightComponent" if spot else "PointLightComponent",
            properties,
            **orientation,
        )

    def authored(self):
        return {
            "FileVersion": 2,
            "SceneId": self.room.scene_id,
            "Actors": list(self.actors.values()),
            "ComponentOrder": self.components,
        }

    def layout(self):
        def origin(actor):
            return actor["Components"][0]["Properties"][1]["Value"]["Matrix"][12:15]

        return {
            "id": self.room.scene_id,
            "scene": "asset://Game/Scenes/" + self.room.path + ".antscene",
            "centerline": [START_X, self.room.end],
            "mainWallCenterY": self.room.width,
            "bay": [self.room.bay_min, self.room.bay_max, self.room.bay_width],
            "clearHeight": self.room.height,
            "actors": {
                key: {"id": actor["Id"], "location": origin(actor)}
                for key, actor in self.actors.items()
            },
            "staticColliders": self.colliders,
            "servicePanels": self.panels,
        }


def segments(low, high, max_length):
    count = math.ceil((high - low) / max_length)
    length = (high - low) / count
    return [(low + (index + 0.5) * length, length) for index in range(count)]


def deck_tiles(scene, key, label, xmin, xmax, ymin, ymax, *, z=-0.10, blocking=True):
    x, y = (xmin + xmax) / 2, (ymin + ymax) / 2
    scene.actor(key, label, (x, y, z))
    for ix, (cx, length) in enumerate(segments(xmin, xmax, 4.01)):
        for iy, (cy, width) in enumerate(segments(ymin, ymax, 2.01)):
            scene.append_mesh(
                key,
                f"tile-{ix}-{iy}",
                "deck",
                (cx - x, cy - y, 0),
                scale=(length / 4, width / 2, 1),
            )
    if blocking:
        scene.block(key, ((xmax - xmin) / 2, (ymax - ymin) / 2, 0.10))


def wall_run(scene, key, label, low, high, side, *, crosswise=False, height=None):
    height = scene.room.height if height is None else height
    middle = (low + high) / 2
    location = (side, middle, height / 2) if crosswise else (middle, side, height / 2)
    scene.actor(key, label, location)
    for index, (position, length) in enumerate(segments(low, high, 4.01)):
        offset = (0, position - middle, 0) if crosswise else (position - middle, 0, 0)
        scene.append_mesh(
            key,
            f"panel-{index}",
            "wall",
            offset,
            yaw=90 if crosswise else 0,
            scale=(length / 4.01, 1, height / 2.74),
        )
    span = (high - low) / 2
    scene.block(key, (0.20, span, height / 2) if crosswise else (span, 0.20, height / 2))


def structures(scene):
    r = scene.room
    deck_tiles(scene, "floor", "Main Service Deck", START_X, r.end, -r.width, r.width)
    deck_tiles(scene, "bayfloor", "Workshop Bay Deck", r.bay_min, r.bay_max, r.width, r.bay_width)
    deck_tiles(
        scene,
        "roof",
        "Overhead Service Deck",
        START_X,
        r.end,
        -r.width,
        r.width,
        z=r.height + 0.04,
        blocking=False,
    )
    deck_tiles(
        scene,
        "bayroof",
        "Workshop Bay Roof",
        r.bay_min,
        r.bay_max,
        r.width,
        r.bay_width,
        z=r.height + 0.04,
        blocking=False,
    )
    wall_run(scene, "leftwall", "Continuous Port Bulkhead", START_X, r.end, -r.width)
    wall_run(scene, "rightwall", "Starboard Entry Wall", START_X, r.bay_min, r.width)
    wall_run(scene, "rightwall-after-bay", "Starboard Exit Wall", r.bay_max, r.end, r.width)
    wall_run(
        scene, "bay-outer-wall", "Service Alcove Outer Wall", r.bay_min, r.bay_max, r.bay_width
    )
    wall_run(
        scene,
        "bay-entry-wall",
        "Service Alcove End Panel",
        r.width,
        r.bay_width,
        r.bay_min,
        crosswise=True,
    )
    wall_run(
        scene,
        "bay-exit-wall",
        "Service Alcove End Panel",
        r.width,
        r.bay_width,
        r.bay_max,
        crosswise=True,
    )
    wall_run(
        scene, "endwest", "Station Arrival Bulkhead", -r.width, r.width, START_X, crosswise=True
    )
    wall_run(
        scene, "endeast", "Service Hall End Bulkhead", -r.width, r.width, r.end, crosswise=True
    )

    wall_run(
        scene,
        "door-bulkhead-left",
        "Pressure Lock Port Wing",
        -r.width,
        -0.69,
        r.door,
        crosswise=True,
    )
    wall_run(
        scene,
        "door-bulkhead-right",
        "Pressure Lock Starboard Wing",
        0.69,
        r.width,
        r.door,
        crosswise=True,
    )
    scene.mesh("door-frame", "Pressure Lock Frame", "frame", (r.door, 0, 1.392))
    scene.mesh(
        "door-lintel",
        "Pressure Lock Header",
        "deck",
        (r.door, 0, (2.78 + r.height) / 2),
        scale=(0.12, 1.04, (r.height - 2.78) / 0.2),
        material="steel",
    )

    for index, (position, length) in enumerate(segments(START_X + 1, r.end - 1, 4.6)):
        for side in (-1, 1):
            if side > 0 and r.bay_min < position < r.bay_max:
                continue
            scene.mesh(
                f"rib-{index}-{side}",
                "Bolted Portal Rib",
                "rib",
                (position, side * (r.width - 0.20), r.height / 2),
                yaw=90,
                scale=(1, 1, r.height / 2.73),
            )
        scene.mesh(
            f"crossbeam-{index}",
            "Ceiling Portal Tie",
            "rib",
            (position, 0, r.height - 0.19),
            yaw=0,
            scale=(1.10, r.width * 2 / 0.44, 0.11),
            material="graphite",
        )
        if index % 2 == 0:
            scene.mesh(
                f"ceiling-run-{index}",
                "Overhead Coolant Transfer",
                "pipe",
                (position, -r.width + 0.6, r.height - 0.42),
                scale=(length / 3, 0.78, 0.78),
            )


def gameplay_markers(scene):
    r = scene.room
    scene.actor("player", "Repair Pilot", (0, 0, 0))
    scene.actor(
        "camera",
        "First-Person Visor",
        (0, 0, 1.63),
        "CameraComponent",
        (
            prop("FieldOfViewYDegrees", "Double", 63),
            prop("AspectRatio", "Double", 16 / 9),
            prop("NearClipPlane", "Double", 0.06),
            prop("FarClipPlane", "Double", 120),
        ),
        camera=True,
    )
    scene.mesh("part", "Suspended Lumen Cell", "battery", (r.part, 0, 1.25), yaw=-15)
    scene.mesh(
        "part-receiver",
        "Induction Receiver Plate",
        "deck",
        (r.part, 0, -0.03),
        scale=(0.18, 0.37, 0.31),
        material="orange_lamp",
    )
    scene.mesh("door", "Lift Pressure Door", "door", (r.door, 0, 1.4))
    scene.actor("checkpoint", "Checkpoint Receiver", (r.checkpoint, 0, 0))
    scene.append_mesh("checkpoint", "visual", "beacon", (0, -1.30, 0), yaw=135)
    scene.actor(
        "exit", "Lift Transfer" if r.name == "arrival" else "Extraction Control", (r.exit, 0, 0)
    )
    scene.append_mesh("exit", "portal", "frame", (0.7, 0, 1.392))
    scene.append_mesh("exit", "button", "beacon", (0.18, -1.36, 0), yaw=130)
    scene.light("receiver-light", "Induction Field", (r.part, 0, 0.48), (0.16, 0.78, 1.0), 7, 2.6)
    scene.light(
        "pressure-warning",
        "Amber Lock Status",
        (r.door - 0.65, -0.70, 2.37),
        (1, 0.42, 0.12),
        12,
        3.2,
    )
    scene.light(
        "checkpoint-light",
        "Checkpoint Approach",
        (r.checkpoint, -1.2, 1.44),
        (0.19, 0.74, 0.91),
        9,
        3.8,
    )
    scene.light(
        "transfer-light",
        "Exit Portal Glow",
        (r.exit, 0, 2.18),
        (0.23, 0.70, 1) if r.name == "arrival" else (0.42, 1, 0.67),
        15,
        4.1,
    )


def atmosphere(scene):
    r = scene.room
    blue = r.name == "arrival"
    scene.actor(
        "sky",
        "Service Hall Reflections",
        (0, 0, 0),
        "SkyLightComponent",
        (
            prop("SkyColor", "LinearColor", [0.35, 0.46, 0.61, 1]),
            prop("GroundColor", "LinearColor", [0.17, 0.16, 0.14, 1]),
            prop("Intensity", "Float", 0.36 if blue else 0.42),
            prop("Environment", "AssetReference", scene.assets.get("environment:station")),
        ),
    )
    scene.actor(
        "directional",
        "Overhead Inspection Key",
        (0, 0, 0),
        "DirectionalLightComponent",
        (
            prop("Color", "LinearColor", [0.64, 0.77, 1.0, 1] if blue else [1, 0.88, 0.68, 1]),
            prop("Intensity", "Float", 1.15 if blue else 0.84),
            prop("Enabled", "Bool", True),
            prop("CastShadows", "Bool", True),
        ),
        yaw=27,
        pitch=55,
    )
    for index, (position, _) in enumerate(segments(-2, r.end - 0.25, 5.0)):
        color = (0.61, 0.78, 1) if index % 2 == 0 else (1, 0.77, 0.51)
        lamp = "cyan_lamp" if index % 2 == 0 else "orange_lamp"
        scene.mesh(
            f"luminaire-{index}",
            "Recessed Dual-Shell Luminaire",
            "deck",
            (position, 0, r.height - 0.175),
            scale=(0.28, 0.14, 0.22),
            material=lamp,
        )
        scene.light(
            f"ceiling-light-{index}",
            "Overhead Service Pool",
            (position, 0, r.height - 0.27),
            color,
            17 if blue else 24,
            6.4,
        )
    scene.light(
        "bay-lamp",
        "Maintenance Bench Inspection",
        ((r.bay_min + r.bay_max) / 2, r.bay_width - 0.75, r.height - 0.3),
        (0.50, 0.77, 1) if blue else (1, 0.51, 0.26),
        36,
        7.2,
        spot=True,
        pitch=80,
    )


def details(scene):
    r = scene.room
    blue = r.name == "arrival"
    tech_pos = (8.5, -1.75, 0) if blue else (22.3, -1.90, 0)
    scene.mesh(
        "technician",
        "T-07 Mobile Repair Technician",
        "technician",
        tech_pos,
        yaw=155 if blue else 70,
    )
    install_panel(
        scene,
        "control-bank",
        "Coolant Calibration Cabinet",
        3.4,
        -2.52 if blue else -3.6,
        1,
        active=False,
    )
    panels = (
        (
            ("panel-grid", "Distribution Grid Cabinet", 8.50, 4.55, -1),
            ("panel-thermal", "Thermal Calibration Cabinet", 21.15, -2.48, 1),
        )
        if blue
        else (
            ("panel-regulator", "Coolant Pressure Regulator", 12.70, 3.60, -1),
            ("panel-return", "Turbine Return Manifold Control", 33.10, 5.82, -1),
            ("panel-log", "Diagnostics Log Terminal", 32.00, -3.52, 1),
        )
    )
    for key, label, x, y, face in panels:
        install_panel(scene, key, label, x, y, face)
    for index, (x, y, yaw) in enumerate(
        ((6.15, 4.4, -90), (9.96, 3.8, 180), (23.7, -1.85, 45))
        if blue
        else ((10.25, -3.15, 90), (24.3, 5.52, 0), (35.2, -3.1, 35))
    ):
        label = "Circuit Diagnosis Workbench" if index == 0 else "Instrument Rack and Tray"
        scene.mesh(f"bench-{index}", label, "bench", (x, y, 0.491), yaw=yaw)
    for index, x in enumerate((1.2, 10.5, 16.5, 25.5) if blue else (1.4, 13.8, 21.1, 31.3, 36.3)):
        y = -r.width + 0.65
        scene.mesh(f"brace-{index}", "Welded Wall Gusset", "brace", (x, y, 0.56), yaw=90)
        scene.mesh(
            f"return-pipe-{index}",
            "Lower Coolant Return",
            "pipe",
            (x + 0.05, y, 1.0),
            scale=(0.95, 1.22, 1.22),
        )
    if blue:
        scene.mesh(
            "bay-blower",
            "Dockside Air Handler",
            "turbine",
            (10.18, 4.82, 0.50),
            yaw=-100,
            scale=(0.68, 0.60, 0.67),
        )
        scene.mesh(
            "distant-conduit",
            "Outer Transfer Coupler",
            "pipe",
            (28.65, 1.78, 1.44),
            yaw=90,
            scale=(0.77, 0.92, 0.92),
        )
    else:
        scene.mesh(
            "turbine-core",
            "Axial Extraction Turbine Core",
            "turbine",
            (28.6, 4.52, 1.04),
            yaw=-90,
            scale=(1.34, 1.28, 1.36),
        )
        scene.block("turbine-core", (0.86, 1.08, 1.05), (0, 0, 0))
        scene.mesh(
            "turbine-supply",
            "Elevated Turbine Feed",
            "pipe",
            (28.6, 4.58, 3.08),
            yaw=90,
            scale=(1.24, 1.36, 1.36),
        )
        scene.mesh(
            "turbine-return",
            "Elevated Turbine Return",
            "pipe",
            (29.9, 5.09, 2.94),
            yaw=90,
            scale=(0.88, 1.02, 1.02),
        )
        scene.light(
            "core-key", "Hot Turbine Inspection Lamp", (27.6, 3.12, 2.8), (1, 0.51, 0.20), 22, 7.7
        )
        scene.light(
            "core-fill",
            "Cool Turbine Instrumentation",
            (29.55, 5.75, 1.54),
            (0.16, 0.56, 1),
            19,
            5.4,
        )


def install_panel(scene, key, label, x, y, face, *, active=True):
    identifier = scene.mesh(key, label, "cabinet", (x, y, 0.975), yaw=90 * face)
    scene.block(key, (0.56, 0.4355, 0.96), (0, 0.0555 * face, -0.015))
    if active:
        scene.panels[key] = {
            "id": identifier,
            "location": [x, y, 0.975],
            "aimAt": [x, y + 0.506 * face, 1.52],
            "standAt": [x, y + 1.28 * face, 0],
            "facing": [0, face, 0],
            "collider": {
                "actor": identifier,
                "kind": "interact",
                "center": [0, 0.525 * face, 0.545],
                "halfExtents": [0.34, 0.09, 0.23],
            },
        }


def compose(assets):
    for room in ROOMS:
        scene = Scene(room, assets)
        # Put the gameplay camera first so an editor open starts in the player view.
        gameplay_markers(scene)
        structures(scene)
        atmosphere(scene)
        details(scene)
        yield scene


def tool_path(root, name):
    executable = name + (".exe" if os.name == "nt" else "")
    candidates = [
        root / executable,
        root / "bin" / executable,
        root / "programs" / name / executable,
    ]
    for config in ("Release", "RelWithDebInfo", "Debug", "MinSizeRel"):
        candidates.extend(
            (root / config / executable, root / "programs" / name / config / executable)
        )
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise FileNotFoundError("Could not find " + name + " in " + str(root))


def run_json(arguments, working_directory, environment):
    process = subprocess.run(
        [str(argument) for argument in arguments],
        cwd=working_directory,
        env=environment,
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    if process.returncode:
        raise RuntimeError(
            f"{Path(arguments[0]).name} exited {process.returncode}\n"
            f"{process.stdout.rstrip()}\n{process.stderr.rstrip()}"
        )
    return json.loads(process.stdout)


def write_json(path, document):
    text = json.dumps(document, ensure_ascii=False, indent=2, sort_keys=True, allow_nan=False)
    path.write_text(text + "\n", encoding="utf-8", newline="\n")


def asset_reference(asset):
    return f"AssetRef(Id={asset['Id']}, Path={asset['AssetPath']}, Type={asset['Type']})"


def build_assets(root, importer, environment):
    assets = {}
    for group, filename in (("StationKit", "StationKit.gltf"), ("Technician", "Technician.glb")):
        destination = root / "Content" / group
        result = run_json(
            [
                importer,
                "--source",
                root / "SourceArt" / filename,
                "--destination",
                destination,
                "--asset-prefix",
                "asset://Game/" + group,
            ],
            root,
            environment,
        )
        if not result["Published"]:
            raise RuntimeError(result["Error"])
        for asset in result["Assets"]:
            # The robot can share existing material keys. Its mesh already owns the robot's native material
            # references internally, while scene-authored material overrides use the station kit.
            assets.setdefault(asset["Key"], asset_reference(asset))
    result = run_json(
        [
            importer,
            "--source",
            root / "SourceArt" / "StationEnvironment.png",
            "--destination",
            root / "Content" / "Environmental",
            "--asset-prefix",
            "asset://Game/Environmental",
            "--linear",
        ],
        root,
        environment,
    )
    if not result["Published"]:
        raise RuntimeError(result["Error"])
    maps = result["Assets"]
    if len(maps) != 1 or maps[0]["Type"] != "Texture" or maps[0]["Key"] != "texture:source":
        raise RuntimeError("Expected one native linear texture from StationEnvironment.png")
    assets["environment:station"] = asset_reference(maps[0])
    required = (
        "door",
        "frame",
        "wall",
        "rib",
        "cabinet",
        "bench",
        "brace",
        "turbine",
        "pipe",
        "battery",
        "deck",
        "beacon",
        "technician",
    )
    missing = sorted({"mesh:" + name for name in required} - assets.keys())
    if missing:
        raise RuntimeError("Missing imported SourceArt meshes: " + ", ".join(missing))
    return assets


def stage_source_art(root):
    if root == SAMPLE:
        return
    target = root / "SourceArt"
    target.mkdir(exist_ok=True)
    for source in (SAMPLE / "SourceArt").iterdir():
        if not source.is_file():
            continue
        destination = target / source.name
        if not destination.exists():
            shutil.copy2(source, destination)


def install_scene(root, scene):
    file = root / "Content" / "Scenes" / (scene.room.path + ".antscene")
    meta = file.with_suffix(".antmeta")
    if file.exists() and not meta.exists():
        raise RuntimeError("Scene file lacks its Repair Station identity: " + str(file))
    if file.exists():
        metadata = json.loads(meta.read_text(encoding="utf-8"))
        prior_scene = json.loads(file.read_text(encoding="utf-8"))
        if (
            metadata["Id"] != scene.room.scene_id
            or prior_scene.get("SceneId") != scene.room.scene_id
        ):
            raise RuntimeError("Destination scene is owned by another document: " + str(file))
    write_json(file, scene.authored())
    references = {}
    for actor in scene.actors.values():
        for component in actor["Components"]:
            for attribute in component["Properties"]:
                if attribute["Type"] != "AssetReference" or not attribute["Value"]:
                    continue
                value = attribute["Value"]
                fields = value[len("AssetRef(") : -1].split(", ")
                identity, asset_path, asset_type = (entry.split("=", 1)[1] for entry in fields)
                references[identity] = {"Id": identity, "Path": asset_path, "Type": asset_type}
    write_json(
        meta,
        {
            "FileVersion": 1,
            "Id": scene.room.scene_id,
            "Type": "Scene",
            "Tags": {"Sample": "Repair Station"},
            "Dependencies": list(references.values()),
        },
    )
    return file


def verify_with_editor(editor, root, scene_files, scratch, environment):
    commands = []
    for scene in scene_files:
        commands.extend(({"op": "open", "path": str(scene)}, {"op": "save"}, {"op": "list"}))
    batch = scratch / "assemble-scene-commands.json"
    write_json(batch, {"version": 1, "commands": commands})
    result = run_json(
        [editor, "--project", root / DESCRIPTOR, "--scene-commands", batch], root, environment
    )
    if not result["ok"]:
        raise RuntimeError(
            "AntEditor could not load and save assembled scenes: " + str(result.get("error"))
        )
    for entry, area in zip((r for r in result["results"] if r["op"] == "list"), ROOMS):
        live_actor_ids = {actor["id"] for actor in entry["actors"]}
        for actor in (
            "player",
            "camera",
            "part",
            "door",
            "checkpoint",
            "exit",
            "floor",
            "leftwall",
            "rightwall",
        ):
            if stable_id(area.name + "/" + actor) not in live_actor_ids:
                raise RuntimeError(
                    "AntEditor changed or dropped the stable actor ID for "
                    + area.name
                    + "/"
                    + actor
                )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project-root", type=Path, default=SAMPLE)
    parser.add_argument(
        "--tools",
        type=Path,
        help="directory with the AntImport and AntEditor executables or CMake output",
    )
    parser.add_argument(
        "--layout-only",
        action="store_true",
        help="print stable actor and collider layout without files or tools",
    )
    args = parser.parse_args()
    if args.layout_only:
        print(json.dumps({scene.room.name: scene.layout() for scene in compose({})}, indent=2))
        return
    if args.tools is None:
        parser.error("--tools is required to assemble native project content")
    tools = args.tools.resolve()
    importer, editor = tool_path(tools, "AntImport"), tool_path(tools, "AntEditor")
    root = args.project_root.resolve()
    root.mkdir(parents=True, exist_ok=True)
    stage_source_art(root)
    (root / "Content" / "Scenes").mkdir(parents=True, exist_ok=True)
    if root != SAMPLE and not (root / DESCRIPTOR).exists():
        shutil.copy2(SAMPLE / DESCRIPTOR, root / DESCRIPTOR)
    scratch = root / (".assemble-station-" + uuid.uuid4().hex)
    scratch.mkdir()
    try:
        environment = dict(os.environ, TMP=str(scratch), TEMP=str(scratch), TMPDIR=str(scratch))
        assets = build_assets(root, importer, environment)
        scenes = list(compose(assets))
        files = [install_scene(root, scene) for scene in scenes]
        verify_with_editor(editor, root, files, scratch, environment)
    finally:
        shutil.rmtree(scratch)
    print(
        json.dumps(
            {"Project": str(root / DESCRIPTOR), "Scenes": [scene.layout() for scene in scenes]},
            indent=2,
        )
    )


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError) as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
