"""Verify a shared shader edit, a C# edit, and an additive checkpoint across staged runs."""

import argparse
import copy
import json
from pathlib import Path

from VerifyStreamingCook import author_additive, dump, run, test_workspace, uid, verify_patch


CHECKPOINT_SOURCE = '''using System.Text.Json;
using Ant.Managed;
namespace RegionFixture;
public sealed class Checkpoint : GameComponent
{
    public Checkpoint(JsonElement args) { _ = args; }
    public override void OnTick(GameCall game)
    {
        if (game.ReadObjectReference("neighbor").IsValid)
        {
            game.Emit("M31ReferenceRestored", "code-a");
            return;
        }
        var neighbor = game.FindActor("@NEIGHBOR@");
        if (neighbor.IsValid && game.WriteObjectReference("neighbor", neighbor))
            game.SaveCheckpoint();
    }
}

public sealed class WalkCheckpoint : GameComponent
{
    public WalkCheckpoint(JsonElement args) { _ = args; }
    public override void OnInteract(GameCall game)
    {
        game.Emit("WalkCheckpointSigned", "fixture");
        game.SaveCheckpoint();
    }
}
'''


def author_walk_fixture(project, shell):
    template = shell["Actors"][0]
    template_root = next(part for part in template["Components"] if part["Id"] == template["RootComponent"])

    def put(part, x, y, z):
        transform = next(item for item in part["Properties"] if item["Name"] == "RelativeTransform")
        transform["Value"] = {"Matrix": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1]}

    def add_standalone_actor(label, position):
        actor = copy.deepcopy(template)
        actor["Id"], actor["Label"] = uid(label), label
        for prop in actor["Properties"]:
            if prop["Name"] == "DebugLabel":
                prop["Value"] = label
        part = copy.deepcopy(template_root)
        actor["Components"] = [part]
        actor["RootComponent"] = part["Id"] = uid(label + "/root")
        part["Owner"] = actor["Id"]
        put(part, *position)
        shell["Actors"].append(actor)
        shell["ComponentOrder"].append(part["Id"])
        return actor["Id"]

    def add_box(label, position, half, kind):
        return {"actor": add_standalone_actor(label, position), "kind": kind,
                "center": [0, 0, 0], "halfExtents": half}

    player = add_standalone_actor("Inspection player", [0, 0, 0.02])
    floor = add_box("Inspection floor", [0, 0, -0.12], [20, 20, 0.12], "block")
    barrier = add_box("Inspection barrier", [4, 0, 1.25], [0.13, 3, 1.25], "block")
    checkpoint = add_box("Inspection checkpoint", [1.90, 0, 1.60], [0.27, 0.32, 0.35], "interact")
    dump(project / "Content/Scenes/Gallery.antscene", shell)
    return player, [floor, barrier, checkpoint], checkpoint["actor"]


def verify_walk(exe, work, checkpoint):
    marker = "AntRuntimeResult "
    points = [
        {"Name": "approach checkpoint", "Feet": [1.05, 0, 0], "Radius": 0.20,
         "RequireRegion": "asset://Game/Scenes/RegionA.antscene", "Interact": True, "InteractActor": checkpoint,
         "ExpectEvent": {"Name": "WalkCheckpointSigned", "Subject": checkpoint, "Value": "fixture"}, "Checkpoint": "save"},
        {"Name": "walk on", "Feet": [3.0, 0, 0], "Radius": 0.20},
    ]
    route = work / "player-walk.json"
    dump(route, {"Version": 1, "Waypoints": points})

    receipts = {}
    for mode in ("async", "wait"):
        save = work / ("player-walk-" + mode + ".save.json")
        report = work / ("player-walk-" + mode + ".report.json")
        params = ["--wait-regions"] if mode == "wait" else []
        run([exe, "--rhi=null", "--frames=400", "--pace-render", f"--walk-route={route}", f"--walk-report={report}", f"--save={save}", *params], marker)
        result = json.loads(report.read_text())
        assert result["complete"] and result["completed"] == 2 and result["streamMode"] == mode
        first, second = result["waypoints"]
        assert first["interactPressed"] and first["interactionActor"] == checkpoint and first["checkpointSaved"]
        assert first["grounded"] and second["grounded"] and first["horizontalTravelMeters"] > 0.8 and second["horizontalTravelMeters"] > 1.7
        assert first["activeRegions"] and abs(second["feet"][0] - 3.0) <= 0.20
        checkpoint_data = json.loads(save.read_text())
        assert abs(checkpoint_data["position"][0] - first["feet"][0]) < 0.0001
        receipts[mode] = result

    restore = work / "player-restore.json"
    restored_report = work / "player-restore-report.json"
    dump(restore, {"Version": 1, "Waypoints": [{"Name": "restore through gameplay", "Feet": points[0]["Feet"], "Checkpoint": "restore"}]})
    run([exe, "--rhi=null", "--frames=200", f"--walk-route={restore}", f"--walk-report={restored_report}",
         f"--save={work / 'player-walk-wait.save.json'}", "--resume"], marker)
    restored = json.loads(restored_report.read_text())
    assert restored["complete"] and restored["waypoints"][0]["checkpointRestored"]
    receipts["restore"] = restored

    blocked = work / "player-blocked.json"
    blocked_report = work / "player-blocked-report.json"
    dump(blocked, {"Version": 1, "Waypoints": [{"Name": "verify solid barrier", "Feet": [5.2, 0, 0], "TimeoutSeconds": 6}]})
    failure = run([exe, "--rhi=null", "--frames=400", f"--walk-route={blocked}", f"--walk-report={blocked_report}",
                   f"--save={work / 'player-blocked.save.json'}"], marker, False)
    assert "movement blocked by Inspection barrier" in failure["error"]
    negative = json.loads(blocked_report.read_text())
    assert not negative["complete"] and negative["waypoints"][0]["blockingSteps"] >= 120
    assert negative["waypoints"][0]["feet"][0] < 4.0
    receipts["blocked"] = negative
    return receipts


def main():
    parser = argparse.ArgumentParser()
    for name in ("cook", "editor", "gallery", "evidence"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    args.evidence.mkdir(parents=True, exist_ok=True)
    with test_workspace(args.evidence, "variants-") as work:
        project, shell = author_additive(args, work)
        dump(project / "Content/Scenes/Gallery.antmeta", {"FileVersion": 1, "Id": shell["SceneId"],
             "Type": "Scene", "Tags": {}, "Dependencies": []})
        camera = next(item["Id"] for item in shell["Actors"] if item["Label"] == "Camera")
        player, walk_colliders, checkpoint_actor = author_walk_fixture(project, shell)
        game = project / "Game"
        game.mkdir(exist_ok=True)
        dump(game / "gameplay.json", {"version": 1, "assembly": "Game/RegionFixture.dll", "saveSlot": "M31",
             "scenes": [{"id": shell["SceneId"], "player": player, "camera": camera, "colliders": walk_colliders,
                        "components": [{"actor": player, "type": "RegionFixture.Checkpoint", "args": {}},
                                       {"actor": checkpoint_actor, "type": "RegionFixture.WalkCheckpoint", "args": {}}]}]})
        (game / "RegionFixture.csproj").write_text('''<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework><AssemblyName>RegionFixture</AssemblyName>
    <AllowUnsafeBlocks>true</AllowUnsafeBlocks><Nullable>enable</Nullable>
  </PropertyGroup>
  <ItemGroup><Compile Include="$(AntManagedSource)" Link="AntManaged.cs" /></ItemGroup>
</Project>
''', encoding="utf-8")
        code = game / "Checkpoint.cs"
        code.write_text(CHECKPOINT_SOURCE.replace("@NEIGHBOR@", uid("RegionB")), encoding="utf-8")
        profile_file = project / "Gallery.antcook"
        profile = json.loads(profile_file.read_text())
        profile["Files"].append({"Source": "Game/gameplay.json", "Path": "Game/gameplay.json"})
        profile["Managed"] = {"Project": "Game/RegionFixture.csproj", "Assembly": "RegionFixture", "Inputs": ["Game/Checkpoint.cs"]}
        dump(profile_file, profile)

        shaders = project / "Shaders"
        shaders.mkdir(exist_ok=True)
        dump(shaders / "project-shaders.json", {"version": 1, "stages": [
            {"name": "probe-vertex", "stage": "vertex", "source": "Vertex.ash", "entry": "VSMain"},
            {"name": "probe-pixel", "stage": "pixel", "source": "Pixel.ash", "entry": "PSMain"},
        ]})
        (shaders / "Vertex.ash").write_text("float4 VSMain(uint id : SV_VertexID) : SV_Position { return float4(id, 0, 0, 1); }\n", encoding="utf-8")
        (shaders / "Pixel.ash").write_text('#include "Tint.ash"\nfloat4 PSMain() : SV_Target0 { return Tint(); }\n', encoding="utf-8")
        tint = shaders / "Tint.ash"
        tint.write_text("float4 Tint() { return float4(1, 0, 0, 1); }\n", encoding="utf-8")

        def cook(name, cache, previous=None):
            output = work / name
            compare = [f"--previous-report={work / (previous + '.cook.json')}"] if previous else []
            result = run([args.cook, f"--project={project / 'Gallery.antproject'}", f"--stage={output}",
                          f"--cache={work / cache}", *compare], "AntCookResult ")
            return output, result, json.loads((work / (name + ".cook.json")).read_text())

        base, _, baseline = cook("base", "cache")
        tint.write_text("float4 Tint() { return float4(0, 1, 0, 1); }\n", encoding="utf-8")
        shader_stage, shader_cook, shader_report = cook("shader-edited", "cache", "base")
        shader_clean, _, _ = cook("shader-clean", "clean-a")
        shader_patch = verify_patch(args.cook, base, shader_stage, shader_clean, work, "shader")
        assert shader_cook["derivedBuilds"] == 0 and shader_report["Managed"]["CacheHit"]
        assert shader_report["Changes"] == {"Assets": {}, "Managed": [], "ProjectShadersChanged": True}
        before, after = baseline["ProjectShaders"]["stages"], shader_report["ProjectShaders"]["stages"]
        assert before[0] == after[0] and before[1]["file"] != after[1]["file"]
        assert set(shader_patch["changedFiles"]) == {"Manifest.json", "Runtime.antproject", "Shaders/project-shaders.json", "Shaders/" + after[1]["file"]}
        assert shader_patch["removedFiles"] == ["Shaders/" + before[1]["file"]]

        code.write_text(code.read_text().replace("code-a", "code-b"), encoding="utf-8")
        code_stage, code_cook, code_report = cook("csharp-edited", "cache", "shader-edited")
        code_clean, _, _ = cook("csharp-clean", "clean-b")
        code_patch = verify_patch(args.cook, shader_stage, code_stage, code_clean, work, "managed")
        assert code_cook["derivedBuilds"] == 0 and not code_report["Managed"]["CacheHit"]
        assert code_report["Changes"] == {"Assets": {}, "Managed": ["DerivationKey", "Game/Checkpoint.cs"], "ProjectShadersChanged": False}
        assert set(code_patch["changedFiles"]) == {"Manifest.json", "Runtime.antproject", "Game/RegionFixture.dll"}

        route = work / "save-route.json"
        dump(route, {"Version": 1, "Keys": [{"Frame": 1, "Position": [20, 0, 0]}]})
        save = work / "checkpoint.json"
        runtime_args = ["--rhi=null", "--frames=3", "--render-hz=60", f"--region-route={route}",
                        "--wait-regions", f"--save={save}"]
        before_save = run([shader_stage / "AntRuntime.exe", *runtime_args], "AntRuntimeResult ")
        checkpoint = json.loads(save.read_text())
        assert checkpoint["version"] == 4 and len(checkpoint["regions"]) == 2
        assert checkpoint["references"]["neighbor"]["object"] == uid("RegionB")
        assert checkpoint["references"]["neighbor"]["scene"] in checkpoint["regions"]
        resumed = run([work / "managed-applied" / "AntRuntime.exe", *runtime_args, "--resume"], "AntRuntimeResult ")
        assert resumed["gameplay"]["restored"] and len(resumed["additiveRegions"]["active"]) == 2
        assert any(event["name"] == "M31ReferenceRestored" and event["value"] == "code-b" for event in resumed["gameplay"]["events"])
        editor_stage = work / "editor-stage"
        editor_timings = work / "editor-timings.json"
        editor_result = run([args.editor, f"--project={project / 'Gallery.antproject'}", f"--stage={editor_stage}",
                             "--run-staged", "--rhi=null", "--max-frames", "3", f"--region-route={route}",
                             "--wait-regions", f"--runtime-timings={editor_timings}",
                             f"--runtime-save={work / 'editor-checkpoint.json'}"], "AntRuntimeResult ")
        assert editor_result["additiveRegions"]["peakActive"] == 2 and editor_timings.is_file()
        walk = verify_walk(work / "managed-applied" / "AntRuntime.exe", work, checkpoint_actor)
        dump(args.evidence / "summary.json", {"shaderPatch": shader_patch, "csharpPatch": code_patch,
             "checkpointRegions": checkpoint["regions"], "initial": before_save["additiveRegions"],
             "resumed": resumed["additiveRegions"], "editor": editor_result["additiveRegions"], "walk": walk})


if __name__ == "__main__":
    main()
