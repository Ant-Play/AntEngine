"""Open, migrate, edit, Cook and replay the checked-in RepairStation door."""

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import uuid


FRAMES = 360
COOK_RESULT = "AntCookResult "
PLAY_RESULT = "AntRuntimeResult "


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def write(path, value):
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def runtime_path(stage):
    return stage / ("AntRuntime.exe" if os.name == "nt" else "AntRuntime")


def actor(document, actor_id):
    return next(item for item in document["Actors"] if item["Id"] == actor_id)


def property_value(component, name):
    return next(item["Value"] for item in component["Properties"] if item["Name"] == name)


def door_shapes(door):
    colliders = [item for item in door["Components"] if item["Type"] == "BoxColliderComponent"]
    assert len(colliders) == 2, colliders
    shapes = {property_value(item, "Kind"): item for item in colliders}
    assert shapes.keys() == {1, 4}, shapes
    assert all(property_value(item, "CoordinateSpace") == 0 for item in colliders)
    assert sum(item["Type"] == "ManagedComponent" for item in door["Components"]) == 1
    return shapes


def opened(play):
    return [event["subject"] for event in play["events"] if event["name"] == "DoorOpened"]


def main():
    parser = argparse.ArgumentParser()
    for name in ("editor", "cook", "sample", "work"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--dotnet-root", type=Path)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    work = args.work.resolve() / ("m27-door-" + uuid.uuid4().hex[:12])
    work.mkdir()
    print(f"RepairStation collision evidence: {work}", flush=True)

    env = os.environ.copy()
    for name, relative in {
        "TEMP": "tmp",
        "TMP": "tmp",
        "TMPDIR": "tmp",
        "DOTNET_CLI_HOME": "dotnet-cli",
        "NUGET_PACKAGES": "nuget",
        "NUGET_HTTP_CACHE_PATH": "nuget-http",
        "APPDATA": "roaming",
        "LOCALAPPDATA": "local",
    }.items():
        path = work / relative
        path.mkdir(exist_ok=True)
        env[name] = str(path)
    env.update(
        DOTNET_CLI_TELEMETRY_OPTOUT="1",
        DOTNET_ADD_GLOBAL_TOOLS_TO_PATH="0",
        DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE="1",
        MSBUILDDISABLENODEREUSE="1",
    )

    def invoke(label, command, marker="", expected_success=True):
        try:
            proc = subprocess.run(
                list(map(str, command)), cwd=work, env=env, stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT, timeout=180,
            )
        except subprocess.TimeoutExpired as error:
            (work / f"{label}.log").write_bytes(error.stdout or b"")
            raise
        (work / f"{label}.log").write_bytes(proc.stdout)
        output = proc.stdout.decode("utf-8-sig", errors="replace")
        success = proc.returncode == 0
        if success != expected_success:
            raise RuntimeError(f"{label} exited {proc.returncode}\n{output[-5000:]}")
        if marker:
            rows = [row[len(marker):] for row in output.splitlines() if row.startswith(marker)]
            if not rows:
                raise RuntimeError(f"{label} did not report a result\n{output[-5000:]}")
            return json.loads(rows[-1])
        return json.loads(output)

    author = work / "Author"
    author.mkdir()
    for name in ("Content", "Game"):
        shutil.copytree(args.sample / name, author / name,
                        ignore=shutil.ignore_patterns("bin", "obj", "Saved", ".git"))
    for name in ("RepairStation.antproject", "RepairStation.antcook"):
        shutil.copy2(args.sample / name, author / name)
    project = author / "RepairStation.antproject"
    scene = author / "Content/Scenes/Arrival.antscene"
    sidecar = author / "Game/gameplay.json"
    old_scene_sha, sidecar_sha = sha(scene), sha(sidecar)
    old_scene = read(scene)
    old_rules = read(sidecar)
    old_scene_rules = next(entry for entry in old_rules["scenes"] if entry["id"] == old_scene["SceneId"])
    old_door = next(entry for entry in old_scene_rules["components"] if entry["type"] == "RepairStation.Door")
    door_id = old_door["actor"]
    part_id = old_door["args"]["requires"]
    assert "LegacyGameplayBindingDigest" not in old_scene

    def editor(label, commands, expected_success=True):
        batch = work / f"{label}.json"
        write(batch, {"version": 1, "commands": commands})
        report = invoke(label, [args.editor.resolve(), "--project", project, "--scene-commands", batch],
                        expected_success=expected_success)
        assert report["ok"] == expected_success, report
        return report

    def cook(label, expected_success=True):
        stage = work / f"stage-{label}"
        command = [args.cook.resolve(), f"--project={project}", f"--stage={stage}",
                   f"--cache={work / 'cache'}"]
        if args.dotnet_root:
            command.append(f"--dotnet-root={args.dotnet_root.resolve()}")
        report = invoke(f"cook-{label}", command, COOK_RESULT, expected_success)
        assert report["success"] == expected_success, report
        return stage, report

    routes = {}
    for label in ("walk", "interact"):
        route = work / f"route-{label}.json"
        write(route, {"version": 1, "simulationHz": 60, "frames": [
            [1, 0, 0, 0, label == "interact" and frame % 10 == 0] for frame in range(FRAMES)
        ]})
        routes[label] = route

    def play(stage, label, route):
        slot = work / f"save-{label}" / "slot.json"
        slot.parent.mkdir()
        report = invoke(
            f"play-{label}", [runtime_path(stage), "--rhi=null", "--render-hz=60",
                              f"--replay={routes[route]}", f"--save={slot}"],
            PLAY_RESULT,
        )
        assert report["success"], report
        outcome = report["gameplay"]
        assert outcome["replayFinished"] and outcome["fixedSteps"] == FRAMES, outcome
        assert outcome["scene"] == old_scene["SceneId"], outcome
        return outcome

    def pair(stage, label):
        return {route: play(stage, f"{label}-{route}", route) for route in routes}

    legacy_stage, _ = cook("v1")
    baseline = pair(legacy_stage, "v1")
    assert opened(baseline["walk"]) == []
    assert opened(baseline["interact"]) == [door_id]
    assert 12.45 < baseline["walk"]["position"][0] < 12.57

    opened_in_editor = editor("open-without-save", [{"op": "list"}])
    live_door = next(item for item in opened_in_editor["results"][-1]["actors"] if item["id"] == door_id)
    assert sum(item["type"] == "BoxColliderComponent" for item in live_door["components"]) == 2
    assert sha(scene) == old_scene_sha and sha(sidecar) == sidecar_sha

    editor("save-migration", [{"op": "save"}])
    migrated = read(scene)
    archive_digest = migrated["LegacyGameplayBindingDigest"]
    assert len(archive_digest) == 64 and sha(scene) != old_scene_sha
    assert sha(sidecar) == sidecar_sha
    original_door = actor(migrated, door_id)
    original_shapes = door_shapes(original_door)
    migrated_stage, _ = cook("migrated")
    migrated_play = pair(migrated_stage, "migrated")
    for route in routes:
        old_play = baseline[route]
        new_play = migrated_play[route]
        assert math.dist(old_play["position"], new_play["position"]) < 0.00001, (old_play, new_play)
        old_events = [(item["step"], item["name"], item["subject"], item["value"]) for item in old_play["events"]]
        new_events = [(item["step"], item["name"], item["subject"], item["value"]) for item in new_play["events"]]
        assert old_events == new_events, (old_events, new_events)

    quarter_turn = math.sqrt(0.5)
    duplicate = editor("duplicate-and-rotate", [
        {"op": "duplicate-actor", "target": door_id, "as": "copy"},
        {"op": "set-transform", "target": "$copy",
         "value": {"location": [9, 0, 1.4], "rotation": [0, 0, quarter_turn, quarter_turn]}},
        {"op": "undo"},
        {"op": "redo"},
        {"op": "save"},
    ])
    copy_id = next(item["id"] for item in duplicate["results"] if item["op"] == "duplicate-actor")
    edited = read(scene)
    assert len(edited["Actors"]) == len(migrated["Actors"]) + 1
    assert copy_id != door_id and actor(edited, door_id) == original_door
    copy_shapes = door_shapes(actor(edited, copy_id))
    assert {item["Id"] for item in copy_shapes.values()}.isdisjoint(
        item["Id"] for item in original_shapes.values()
    )

    offset = {"location": [0, 0.25, 0], "rotation": [0, 0, 0, 1], "scale": [1, 1, 1]}
    reparent = editor("add-transformed-parent", [
        {"op": "add-component", "target": copy_id, "type": "SceneComponent", "as": "parent"},
        {"op": "set-property", "target": "$parent", "name": "RelativeTransform", "value": offset},
        *({"op": "reparent-component", "target": item["Id"], "parent": "$parent"}
          for item in copy_shapes.values()),
        {"op": "save"},
    ])
    spatial_parent = next(item["id"] for item in reparent["results"] if item["op"] == "add-component")
    edited = read(scene)
    bound_shapes = door_shapes(actor(edited, copy_id))
    assert all(item["Parent"] == spatial_parent for item in bound_shapes.values())
    assert actor(edited, door_id) == original_door
    assert edited["LegacyGameplayBindingDigest"] == archive_digest
    durable_scene = scene.read_bytes()
    editor("reopen-and-save", [{"op": "save"}])
    assert scene.read_bytes() == durable_scene and sha(sidecar) == sidecar_sha

    edited_stage, _ = cook("edited")
    stage_manifest_sha = sha(edited_stage / "Manifest.json")
    edited_play = pair(edited_stage, "edited")
    expected_stop = 9 - offset["location"][1] - property_value(bound_shapes[1], "HalfExtents")[1] - old_scene_rules["radius"]
    # One fixed movement step allows for the motor's approach and contact skin.
    assert abs(edited_play["walk"]["position"][0] - expected_stop) < 0.06, edited_play["walk"]
    assert opened(edited_play["walk"]) == []
    assert opened(edited_play["interact"]) == [copy_id, door_id], edited_play["interact"]
    assert edited_play["interact"]["position"][0] > 13.75, edited_play["interact"]
    assert [event["subject"] for event in edited_play["interact"]["events"]
            if event["name"] == "PartCollected"] == [part_id]

    # The exact archive marker distinguishes an imported v1 list from authors
    # independently defining the same role in both the scene and the sidecar.
    try:
        unmarked = dict(edited)
        del unmarked["LegacyGameplayBindingDigest"]
        write(scene, unmarked)
        dual_editor = editor("reject-dual-authority", [{"op": "status"}], expected_success=False)
        dual_stage, dual_cook = cook("reject-dual-authority", expected_success=False)
        assert not dual_stage.exists()
        for diagnostic in (dual_editor["error"]["message"], dual_cook["error"]):
            assert "duplicate binding" in diagnostic and "actor" in diagnostic and "component" in diagnostic, diagnostic
    finally:
        scene.write_bytes(durable_scene)

    archived = sidecar.read_bytes()
    first_door_block = next(item for item in old_scene_rules["colliders"]
                            if item["actor"] == door_id and item["kind"] == "block")
    first_door_block["halfExtents"][0] += 0.025
    try:
        write(sidecar, old_rules)
        reject_open = editor("reject-changed-archive", [{"op": "status"}], expected_success=False)
        assert "bindings changed after migration" in reject_open["error"]["message"], reject_open
        rejected_stage, reject_cook = cook("reject-changed-archive", expected_success=False)
        assert "bindings changed after migration" in reject_cook["error"], reject_cook
        assert not rejected_stage.exists()
        assert scene.read_bytes() == durable_scene
        assert sha(edited_stage / "Manifest.json") == stage_manifest_sha
    finally:
        sidecar.write_bytes(archived)

    collapsed = editor("collapse-parent-edit", [
        {"op": "set-property", "target": spatial_parent, "name": "RelativeTransform",
         "value": dict(offset, scale=[0, 1, 1])},
        {"op": "save"},
    ], expected_success=False)
    assert collapsed["error"]["op"] == "set-property", collapsed
    assert scene.read_bytes() == durable_scene

    # Supply malformed authored content directly to Cook to exercise its own
    # publication preflight independently of the inspector's normal guard.
    parent_record = next(item for item in actor(edited, copy_id)["Components"]
                         if item["Id"] == spatial_parent)
    property_value(parent_record, "RelativeTransform")["Matrix"][0:4] = [0, 0, 0, 0]
    try:
        write(scene, edited)
        bad_stage, rejected_cook = cook("collapse-parent", expected_success=False)
        assert not bad_stage.exists()
    finally:
        scene.write_bytes(durable_scene)
    diagnostics = {
        "editor": collapsed["error"]["message"],
        "cook": rejected_cook["error"],
    }
    for diagnostic in diagnostics.values():
        assert copy_id in diagnostic and "RelativeTransform" in diagnostic, diagnostic
        assert any(item["Id"] in diagnostic for item in bound_shapes.values()), diagnostic
    assert sha(sidecar) == sidecar_sha and sha(edited_stage / "Manifest.json") == stage_manifest_sha
    write(work / "results.json", {
        "originalDoor": door_id, "copiedDoor": copy_id, "spatialParent": spatial_parent,
        "legacySource": sidecar_sha, "migrationDigest": archive_digest,
        "originalScene": old_scene_sha, "editedScene": hashlib.sha256(durable_scene).hexdigest(),
        "editedPackageManifest": stage_manifest_sha, "expectedBlockedX": expected_stop,
        "replays": {"v1": baseline, "migrated": migrated_play, "edited": edited_play},
        "singularDiagnostics": diagnostics,
    })


if __name__ == "__main__":
    main()
