# AntEditor command reference

## Start a project

Start at the repository root with [AntEditor.cmd](../../AntEditor.cmd). Follow the [project browser guide](../../README.md#创建第一个项目) to create a project with **New Project** or select an existing `.antproject` with **Open Project**. An empty project starts with a camera in `Content/Scenes/Startup.antscene`. **File → Open...** opens a scene inside the project.

The commands below are for automation. The root launcher forwards the arguments to the editor. For day-to-day editing, open the same project in the browser. For Alder Creek, follow the [sample guide](../../Samples/AlderCreek/README.md) to prepare its assets first.

## Run scene commands

Run PowerShell from the repository root. Close the interactive editor before modifying the same files in a batch. Save the following UTF-8 JSON as `edit.json` in the repository root. Choose a new project where `Content/Rig.antscene` does not yet exist. The batch creates a camera rig, edits the field of view and saves the scene.

```json
{
  "version": 1,
  "commands": [
    {"op":"new"},
    {"op":"create-actor","label":"Camera rig","as":"rig"},
    {"op":"set-transform","target":"$rig","value":{"location":[0,0,150]}},
    {"op":"add-component","target":"$rig","type":"CameraComponent","as":"camera"},
    {"op":"set-property","target":"$camera","name":"FieldOfViewYDegrees","value":60},
    {"op":"save-as","path":"Content/Rig.antscene"},
    {"op":"list"}
  ]
}
```

```powershell
$project = Read-Host 'Absolute path to the .antproject file, without quotes'
.\AntEditor.cmd --project "$project" --scene-commands ".\edit.json"
```

The command file path is relative to the process working directory. Scene paths can be project-relative, absolute, or an `asset://` path. Save inside a project content root, using the `.antscene` extension.

## Commands

Use an authored object GUID for a target, or use `$selected` for the currently selected actor. Creation commands accept an optional unique `as` name, return the new `id`, and allow subsequent commands to use `$name`. Aliases are local to the batch and are cleared when the scene identity changes.

| Operation | Fields and result |
| --- | --- |
| `status` | Returns the document `state`. |
| `list` | Returns ordered `actors` with labels, IDs, root IDs, component types and attachment parents. |
| `root-component` | Returns the root component ID of actor `target`; optional `as` makes the component addressable by later commands. |
| `assets` | Returns registered asset paths and types. |
| `inspect` | `target`. Returns the reflected type and a `properties` object keyed by canonical property name. |
| `new`, `open-startup`, `reopen`, `recover` | Replace the current document. Add `"discard":true` to discard pending edits. Recovery opens an untitled, dirty document. |
| `open` | `path`, optional `discard`. |
| `save`, `save-as`, `write-recovery` | `save` writes the current path. `save-as` takes a new `path`. Saving a copy of an existing scene assigns new scene and object IDs. `write-recovery` writes a project recovery snapshot. |
| `undo`, `redo` | Move the document history by one edit. |
| `begin-transaction`, `commit-transaction`, `cancel-transaction` | Group edits into one undo step, or restore the state at the beginning of the group. Finish the group before saving, replacing the scene, undoing or ending the batch. |
| `select` | `target`, or `null` to clear selection. |
| `create-actor`, `create-mesh-actor` | Supply `label` or `asset`, respectively. In Gallery, use `"asset":"asset://Game/Meshes/Crate.antmesh"`. |
| `duplicate-actor`, `delete-actor`, `rename-actor` | `target`. Renaming also takes `label`. |
| `duplicate-actors` | `targets` is an array of distinct actor IDs or aliases. `ids` returns the copies in the same order. Optional `as` assigns one new alias per copy. References between copied objects follow the copies and references to the rest of the scene retain their targets. |
| `add-component`, `remove-component` | Add to an actor `target` with a reflected `type`. Remove using the component's own `target` ID. |
| `reparent-component` | Component `target` and `parent`. Use `null` to detach. |
| `set-transform` | Actor `target` and `value` with one or more of `location` (XYZ), `rotation` (quaternion XYZW), and `scale` (XYZ). Omitted fields keep their current values. |
| `set-transforms` | `edits` contains `{ "target": "...", "value": { ... } }` entries for distinct actors. The batch becomes one undo step. |
| `set-property` | Object `target`, property `name` and JSON `value`. The reflected type determines how to decode the value. |

Property values use JSON booleans, integers, numbers and strings. Vectors, quaternions and linear RGBA colors use numeric arrays. A transform property requires all three transform fields. Asset references take an asset path or a serialized asset reference. Object references take a GUID or alias. Use `null` to clear a reference where the property allows it.

## Project gameplay components

Use `managed-types` to inspect project component IDs, CLR names, field IDs, field kinds and declared defaults. `refresh-managed-types` checks the current C# project. A failed compile leaves the last published schema available for inspection and returns a diagnostic. The Inspector uses this same metadata and supports actor and asset selection.

Use `add-managed-component` with the actor `target`, stable `type` and an optional alias. `inspect-managed` reads instance values, overrides and diagnostics. `set-managed-field` takes the component `target`, field ID and a typed JSON `value`. Actor fields accept an authored ID, a batch alias or null. Asset fields accept an Ant asset reference. These ordinary edits support v2 preview, revision preconditions and undo. An already stored scalar field uses an object-local transaction for individual edits.

Opening a legacy gameplay project imports its scene-specific collision and C# bindings in memory. `state.gameplayUpgradePending` identifies a scene awaiting an explicit save. The scene records the digest of the exact archived bindings on save. If the archived lists diverge, the diagnostic identifies the scene to reconcile. A new v2 gameplay configuration declares player, camera and settings per scene and stores instance bindings on the scene or prefab. [Sorting Room example](../../Samples/SortingRoom/README.md)

## Capture the rendered editor viewport

After the [editor build](../build.md), the following command renders the bundled Gallery project in a hidden window for eight frames. Choose a fresh capture filename on each run.

```powershell
.\AntEditor.cmd --project Samples\Phase2Gallery\Gallery.antproject --rhi=d3d12 --render-hidden --max-frames 8 --frame-report --viewport-capture=out\gallery-viewport.ppm
```

The image comes from the editor's scene viewport texture before ImGui compositing. `AntEditorViewportCapture` reports the source project, frame number, dimensions and count of pixels whose RGB differs from the first pixel. `AntRenderFrameReport` describes that same frame. Its `view.target` is `editorViewport` for this capture and `swapChain` for a regular AntRuntime frame report. Scene draw counts, project raster passes and native surface pipeline binds describe the rendered work. Virtual texture, geometry and shadow counters report page residency and feedback, and `feedbackFrame` identifies the completed sample used for the virtual rendering statistics.

## Reading a version 1 result

Omit the input `version` to use version 1. Every response identifies its protocol version. An unsupported input version fails before the project opens.

Standard output contains one JSON object. On success, `ok` is true, `results` contains one entry per command in order, and `state` describes the final document. An empty command list reads its initial state. `state.dirty` means there are edits to save. Use `save` or `save-as` in the same batch to keep those edits across processes.

Execution stops at the first failure. For a failed command, `error.index` is zero-based, `error.op` gives the operation when available, and `error.message` gives the reason. The response includes the earlier completed commands and the document state at failure. Files already saved by earlier commands retain those writes.

A failure during an open transaction rolls its edits back. The response reports the rollback outcome in `transactionCanceled`. Canceling a group also releases aliases created inside it. An unfinished transaction at the end of input reports `error.op` as `end-of-batch` and `error.index` as the number of commands.

| Exit code | Meaning |
| --- | --- |
| 0 | All commands succeeded. |
| 2 | Invalid command-line input, unreadable batch, or malformed JSON. |
| 3 | Project or startup scene could not be opened. |
| 4 | Command parameters or a document operation failed. |
| 5 | The result could not be encoded as JSON. |

## Preview and commit a version 2 batch

`.\AntEditor.cmd --scene-command-schema` prints the JSON schema, command capabilities, example input and error codes. Call `types`, `assets`, and `list` to discover reflected property types, registered assets and authored object IDs.

```json
{
  "version": 2,
  "mode": "preview",
  "scene": "asset://Game/Scenes/Startup.antscene",
  "save": true,
  "commands": [
    {"op":"create-actor","label":"Door","as":"door"},
    {"op":"set-transform","target":"$door","value":{"location":[4,0,0]}}
  ]
}
```

Omit `scene` to use the project startup scene. Preview executes edits against a private document and returns the affected objects, associated asset references and scene output path. IDs for created objects are provisional. Refer to them through aliases within the batch. `preview-prefab-refresh` reports component additions and removals, attachment changes, and overrides that carry forward or block the refresh. Pass its `templateFingerprint` to `refresh-prefab` as `expectedTemplateFingerprint` to reject a changed template. `set-transforms` takes an `edits` array of `target` and `value` pairs and applies the same multi-object edit used by the viewport.

To commit a mutating batch, set `mode` to `commit` and add `expectedDocumentVersion` and `expectedDiskFingerprint` using the values from preview. The document version is the SHA-256 of the current canonical scene. The disk fingerprint is the SHA-256 of the actual source file, or `missing` for an untitled scene. A conflict returns `version_conflict` and the observed versions. A failed command includes its zero-based index and rolls back the batch. A successful batch creates one undo entry. Set `save` to `true` to atomically replace an existing scene file as the final operation. A commit without `save` loses its in-memory changes when the command process exits. Operations that write other files, including `save-as`, `create-prefab`, and `apply-prefab-override`, belong to the version 1 workflow.

**Play in Viewport** copies the unsaved scene into a separate world. Use **Pause**, **Step**, and **Stop** from the Play menu. **Play Saved Scene** and **Save and Play** run a packaged copy in a separate process. The staged task records its `taskId`, stage directory, and outcome in an `AntEditorPlayResult` JSON line. Use **Cancel Staged Play** while it is queued, cooking, or running.

## Inspect a staged walk

For a concrete route see the [Alder Creek walk file](../../Samples/AlderCreek/Game/Tours/MainWalk.json). The staged player accepts `--walk-route` and `--walk-report`. Each waypoint requires the player's feet to enter its horizontal radius and height tolerance. Use a separate save file for automated runs.

`Feet` and optional `LookAt` use Ant world coordinates in meters. Supply `InteractActor` to aim at its current enabled interaction box when `LookAt` is absent. The ordinary interaction ray and range determine whether the action reaches the actor. `ExpectEvent` can additionally match `Subject` and `Value`. Defaults are `Radius` 0.28 m, `HeightTolerance` 0.28 m and `TimeoutSeconds` 18. A `Checkpoint` of `save` requires the interaction's gameplay save event. A `Checkpoint` of `restore` verifies a fresh run launched with `--resume` and the matching `--save` path. The report includes actual feet, look direction, blockers, interactions, checkpoints, active regions, step counts and wall-clock wait. `--frames` acts as an optional ceiling, and the runtime ends after the last completed waypoint. The player walkthrough and `--region-route` are separate modes.

`livePlayerControl` correlates dispatched gameplay movement or look input to a successful `Present` return after fixed-step simulation changes the player's feet or orientation. The launch harness and runtime calibrate against Windows QPC. The reported total includes startup and the harness's first input. The render tail summaries give p95 and p99 for the presented frame interval, CPU critical path and matched GPU frame samples after the trace warmup. Recorded replay and diagnostic camera tracks do not increment the live gameplay counters.

## Material instances

An `.antmat` material instance uses `AntMaterial 4` and a `Parent` asset reference. Its `Override.` properties replace only the named values. For example, `Override.Roughness = 0.24` inherits the parent color, textures and coverage. An explicit empty texture override clears the slot. Removing the override resumes inheritance.

Set or clear one property atomically with the same project registry used by scene commands. The command returns a material fingerprint that a later edit can require with `--expected-fingerprint`.

For a material instance, invoke the root launcher with `--material-instance`, a `--project` descriptor, its registered `--asset` path and a property `--name`. Use either `--value` or `--clear`. A scene's `assets` result provides the project-specific asset paths.

Supported property names are `BaseColor`, `AlbedoTexture`, `NormalTexture`, `OrmTexture`, `Metallic`, `Roughness`, `NormalScale`, `Emissive`, `AlphaMode`, `AlphaCutoff`, `DoubleSided`, `SpecularFactor`, and `SpecularColor`. Use the material file's literal syntax, such as `Color(0.4, 0.2, 0.1, 1)`, `MASK`, or `true`. Assign an instance to a mesh through the `Material` property in a regular scene command.

## Documents and references

Use `.\AntEditor.cmd --scene-command-schema` to discover the supported operations. A version 1 batch can keep multiple scenes open for the duration of the process. Use `open-tab` with `path`, `tabs` without arguments and `switch-tab` or `close-tab` with the scene GUID in `scene`. Each tab remembers the selection, history and disk fingerprint. Save dirty documents before closing. A version 2 transaction owns one scene. Use its explicit `scene` field to target an additive district.

For a prepared [Alder Creek project](../../Samples/AlderCreek/README.md), the following batch selects the diner scene.

```json
{
  "version": 2,
  "mode": "preview",
  "scene": "asset://Game/Scenes/DinerInterior.antscene",
  "save": true,
  "commands": [
    {"op":"types"},
    {"op":"managed-types"},
    {"op":"assets"},
    {"op":"list"},
    {"op":"references"}
  ]
}
```

- Filter `references` with `value` equal to the exact asset path, ID, scene object GUID or `missing`. Each result records the owning actor, target object, property and resolution state. `dependencies` takes `asset` and returns the direct dependencies and users.
- `replace-references` takes `from` and `to` for a compatible asset replacement within the open document. Use `repair-references` as the **first** command with an explicit scene in version 2 when a missing asset prevents normal loading. Supply the missing logical path and an existing replacement path. This stages the repair before validating the document.
- Use `preview-pose` with the mesh component GUID in `target`, a clip name in `clip` and a nonnegative sample time in `seconds`. The response includes the clip names and joint count.
- Preview the actual mutation batch, check `changes`, then repeat the same batch with `mode` set to `commit`, copying `documentVersion` to `expectedDocumentVersion` and `diskFingerprint` to `expectedDiskFingerprint`. On conflict, query and preview again. Reopen to verify the saved references. [VerifyWorkspace.py](../../Samples/AlderCreek/VerifyWorkspace.py) exercises the full sequence, including rollback after a failed command.

## Planting a district

Use **Window → Foliage brush** or the `paint-foliage` operation. In local Ant coordinates, `center` is XYZ in metres and each `exclude` entry is X, Y and radius. The optional `project` casts onto blocking geometry and rejects steep surfaces. For a hand placement use zero radius, count 1, a specified yaw in degrees and `project=false`. For a brush, supply the seed, count, radius and minimum spacing. Reusing a stroke reproduces the transforms on the same ground. Each invocation allocates fresh scene IDs. Read back `placements` to see how many attempts succeeded.

This fragment belongs inside a batch. Replace the mesh path with one returned by `assets` in your project.

```json
{
  "op":"paint-foliage",
  "stroke":{
    "species":3, "seed":1228, "center":[0,0,0], "count":8, "project":false,
    "radius":4, "spacing":0.56, "exclude":[[0,0,1]],
    "layers":[{"asset":"asset://Game/Meshes/Crate.antmesh","distance":0}]
  }
}
```

[PlantTown.py](../../Samples/AlderCreek/SourceArt/Nursery/PlantTown.py) shows the actual hill survey, exclusion disks and tree collisions used in Alder Creek.

## Following a frame through the player

Record `--timings` on a bounded player run, retaining its CPU and GPU traces beside the timing JSON. Use [InspectFrame.py](../../programs/AntEditor/Tools/InspectFrame.py) with the same packaged game directory and timings file. The output is a `.antframe.json` report.

If the frame is omitted, the tool selects a slow CPU frame after warmup. Pass `--actor` with a GUID or `--asset` with a logical path or ID to follow a dependency. Open the report in **Window → Frame diagnostics**. The frame and submission fence join the CPU and GPU work. A separate wait fence can point to a previous GPU frame. The collection frame of an I/O event may be later than its actual read. Traces bind to the verified manifest hash. Older captures also require the original manifest file.
