# AntEditor command reference

## Start a project

Start at the repository root with [AntEditor.cmd](../../AntEditor.cmd). The [project browser](../../README.md#创建第一个项目) lets you choose a game template, reopen a recent project or browse to an existing `.antproject` file. Inside the editor, **File → New Project** and **File → Open Project** switch projects. Use Ctrl+O to open a level in the current project. Pass `--project <file>` to skip the browser.

Run the PowerShell examples from the repository root. The launcher forwards the arguments to AntEditor. The examples use an `AntProjects` folder under your home directory. For Alder Creek, follow the [sample guide](../../Samples/AlderCreek/README.md) to prepare its assets first.

Create a project without opening a window by passing a descriptor filename in a new or empty directory. The command creates the project and exits. With no `--template` option, it creates a blank project.

```powershell
.\AntEditor.cmd --new-project "$HOME\AntProjects\Garden\Garden.antproject" --template=blank
.\AntEditor.cmd --new-project "$HOME\AntProjects\Trail\Trail.antproject" --template=first-person
.\AntEditor.cmd --new-project "$HOME\AntProjects\Runner\Runner.antproject" --template=third-person
.\AntEditor.cmd --project "$HOME\AntProjects\Runner\Runner.antproject"
```

Every project starts with `Content/Scenes/Startup.antscene`, a sun, an HDR environment and three reusable shapes in `Content/Starter`. All three templates select the shared Desktop render profile. The two playable templates also include `Game/Starter.cs`, `Game/gameplay.json`, rendering settings and a cook profile. The editor prepares C# types in the background with the .NET 10 SDK when you inspect a component or request Play. Press F5 in the editor to play or pause, F10 to step when paused, and Escape to stop. See [game templates](editor-game-templates.md) for controls and source locations.

Use **File → New Level** to choose a floor with collision, daylight alone, or an empty level. Ctrl+S accepts a short name and saves under `Content/Scenes`. Use Ctrl+O to reopen a level. Alt+S starts physics simulation on a copy, including levels without a gameplay setup. Esc stops simulation.

## Views, materials and sequences

Use `--quad-view` for three orthographic work planes alongside the perspective viewport. `--section-view` also places a section plane near the selection in each projection. Shift+V switches between one view and four. Use the Layers icon and Alt+wheel to change a cut without editing the geometry.

```powershell
$project = "$HOME\AntProjects\Runner\Runner.antproject"
.\AntEditor.cmd --project $project --section-view "--select-actor=Cargo 1"
.\AntEditor.cmd --project $project "--filter-content=type:material uses:Alloy"
.\AntEditor.cmd --project $project --asset-tab=asset://Game/Starter/Kestrel.antmesh --inspect-asset=asset://Game/Starter/Bronze.antmat --material-graph
.\AntEditor.cmd --project $project --paint-material=asset://Game/Starter/Bronze.antmat
.\AntEditor.cmd --project $project --timeline
```

Repeat `--asset-tab` to put up to 32 assets on the tab bar without loading them into additional preview worlds. `--material-graph` needs an editable base material. In Paint mode, Ctrl+click samples the hit section. A drag applies the material to every touched mesh component in one undoable transaction.

The timeline edits the sequence of the active saved level. The editor stores keys in `Config/Sequences/<scene-id>.json`. Use `--sequence-frame=45` for a fixed sample or `--play-sequence` to advance continuously. A standalone build can play its entry level's sequence with `--play-sequence` or `--loop-sequence`.

```powershell
.\AntEditor.cmd --project $project --rhi=d3d12 --render-hidden --window-size=960x540 --sequence-size=1920x1080 --export-sequence=0:180 --sequence-format=mp4 --max-frames=193
```

The sequence must contain keys. The range includes both endpoints. Hidden sequence exports wait for queued virtual asset builds before rendering subsequent frames. If preparation fails or the time budget expires, the command reports a failure. Allow 12 warmup frames plus one frame per output. Select `png` for individual images. Use `--sequence-size=WIDTHxHEIGHT` to render at a fixed resolution independent of the editor window. Dimensions can range from 128 to 3840 pixels, with at most 8,294,400 pixels in total. Use even dimensions for silent H.264 video with Windows Media Foundation. Omit `--sequence-size` to use the current viewport size. Only in this mode will the MP4 encoder crop an odd dimension down to an even value. Each successful take includes a manifest under `Saved/Sequences`.

## Package and profile a saved project

```powershell
.\AntEditor.cmd --project $project --package-panel
.\AntEditor.cmd --project $project "--package-level=$HOME\AntProjects\Runner\Content\Scenes\Startup.antscene"
.\AntEditor.cmd --project $project --performance --editor-fps=60
.\AntEditor.cmd --project $project --render-hidden --rhi=d3d12 --max-frames=600 --editor-fps=60 "--editor-profile=$HOME\Runner-01.csv"
```

For repeatable level comparisons, add `--wait-for-previews` to a bounded hidden D3D12 run of at least two frames. After a frame requests virtual assets, the next frame waits for that batch and publishes the results. The preparation deadline is three minutes after the first wait. If the final frame still has pending builds or a request failed, capture fails. Use the normal asynchronous path when measuring loading and interactive performance.

The panel lets you pick the project default or the active saved scene. The level command creates a new build directory under `Saved/Builds/Windows` and runs the packaged executable in validation mode. Check the `AntEditorPackageResult` line for `success`, `stage` and the runtime's `validatedOnly`. Copy the whole `Game` directory to distribute it. The sibling files `BuildReport.json`, `Cook.log` and `Validation.log` describe the build.

To show the startup breakdown, use `--performance=loading` or press **Ctrl+Shift+F1** and select **Loading**. The bar covers the last project open. Hover for separate renderer and pre-draw timings. The rows below the bar describe the selected frame. The other pages are `frame`, `cpu` and `resources`.

Frame profiling requires a new CSV file and 2 to 65,536 hidden D3D12 frames. `--editor-fps` accepts 15 to 240. Without this option the editor uses VSync. `intervalMs` covers consecutive Present returns. `renderMs` includes CPU recording and waits. GPU samples are matched to the frame and submission fence. A missing asynchronous result leaves an empty cell. `pacingMs` is time spent in the frame limiter. Avoid screenshot options in timing runs since readback can delay the captured frame.

The log emits one `Editor startup` line when the first level frame has been presented. `mode=direct` starts at project open. `mode=browser` starts when a project is requested in the launcher. The four spans `projectMs`, `rendererMs`, `prepareMs` and `firstDrawMs` add up to `totalMs`. The sample excludes time spent choosing a project. First-frame pipeline work can overlap graph preparation. The `joinMs` field reports only time waiting for it to finish.

The editor reads matching virtual geometry records during initial loading when enough memory is available. Once the level is open, the editor publishes up to two completed virtual previews per interactive frame. It keeps the current texture visible until the matching render pipelines are ready. `previewStaged` counts built results still included in `previewPending`. To compare startup behavior, capture the first 60 frames as well as steady state. `--no-editor-preview-pacing` publishes the available results immediately and may cause a draw to wait on compilation. `--no-editor-pipeline-warmup` disables predictive compilation for virtual preview textures. `--no-editor-level-cache` releases the authoring renderer when entering an asset or Play world and disables shared Play geometry. `--no-preview-resource-sharing` disables resource borrowing and cross-world trace caches. These switches are diagnostic. An explicit `--wait-for-previews` capture drains the current build queue before advancing.

On supported Windows systems the editor stores a D3D12 pipeline library in `Saved/DerivedData/Pipelines`. Use `--no-pipeline-library` to isolate disk reuse or `--no-pipeline-cache` to disable device-local program reuse as well. Compare the library's reported hit and miss counts on the same adapter and driver.

Use `--play-in-viewport` to start Play in an open level. A project with C# scripts may report `PreparingPlay` before its first `Play` frame. `managedPending` indicates a queued build. `managedBuildMs` records the latest completed job duration and can appear on many rows. An empty `managedCacheHit` cell means no successful publish result is available.

To check three Play and return cycles, start a fresh profile in a project with a playable startup scene.

```powershell
.\AntEditor.cmd --project $project --render-hidden --rhi=d3d12 --rhi-validation=required --max-frames=540 --editor-fps=60 --smoke-play-cycle --frame-report "--editor-profile=$HOME\Play-01.csv"
```

Each cycle keeps the game running for 60 frames. The check verifies that stopping Play restores the scene revision, selection and loaded asset count. Use `residentMeshes` and `residentTextures` to check how many level resources the temporary world reused. `giStaticHits` and `giMovingHits` count reused CPU trace data. `giCacheBytes` tracks the retained data for that cache. The game still computes current lighting, animation and poses.

For static depth comparisons, `--no-editor-shadow-cache` forces the conventional directional depth pass. `--compare-editor-shadows` alternates 60-frame blocks within a bounded level profile. Compare matched scene and residency states using `previewReady`, `previewPending`, `triangles` and `depthReused`. Moving between levels, changing the view, or interacting with a mesh may invalidate a match. During bounded editor runs, `--frame-report` generates the full render graph on the final frame.

## Window layout

Interactive windows adapt to the desktop work area. Hidden captures and bounded runs default to 1280 × 720. Use `--window-size=WIDTHxHEIGHT` to request a fixed client size from 800 × 480 to 7680 × 4320. Use `--immersive` to expand the viewport and F11 to toggle it. Use `--content-drawer` or Ctrl+Space to open asset search. Ctrl+K searches commands, actors and assets together.

`--view` accepts `perspective` (default), `top`, `bottom`, `front`, `back`, `left`, or `right`. These options affect the workspace only. They leave the authored camera unchanged.

```powershell
.\AntEditor.cmd --project "$HOME\AntProjects\Runner\Runner.antproject" --window-size=1600x900 --immersive
.\AntEditor.cmd --project "$HOME\AntProjects\Runner\Runner.antproject" --view=top --content-drawer
```

## Choose a workspace

Use `--layout=level` for the viewport with Outliner and Details. The other layouts are `placement` for the left shelf, `content` for a docked browser, and `build` for both. Repeat `--select-actor` with an exact label or a scene object ID. The last match becomes the primary selection. A missing or ambiguous label is an error. Add `--frame-selection` to focus the group.

```powershell
.\AntEditor.cmd --project "$HOME\AntProjects\Runner\Runner.antproject" --layout=build
.\AntEditor.cmd --project "$HOME\AntProjects\Runner\Runner.antproject" "--select-actor=Cargo 1" "--select-actor=Cargo 2" --frame-selection
.\AntEditor.cmd --project "$HOME\AntProjects\Runner\Runner.antproject" --lighting --lighting-preset=Dusk
.\AntEditor.cmd --project "$HOME\AntProjects\Runner\Runner.antproject" --inspect-asset=asset://Game/Starter/Kestrel.antmesh
.\AntEditor.cmd --project "$HOME\AntProjects\Runner\Runner.antproject" --references=asset://Game/Starter/Bronze.antmat
.\AntEditor.cmd "--browse-projects=$HOME\AntProjects"
```

The preset switch previews a saved entry without editing `Config/Rendering.json`. Use the lighting mixer to save changes. Open the reference graph and the single-asset inspector in separate invocations. To launch a newly saved game level, set its controls in **Play → Player and Camera** before choosing **Set current as default** under **File → Project Settings**.

### Inspect an editing tool at startup

Use these options with a saved project. Placement preview arms the tool and leaves the level untouched until you click inside the viewport.

```powershell
$project = "$HOME\AntProjects\Runner\Runner.antproject"
.\AntEditor.cmd --project $project --theme=midnight --accent=teal --ui-scale=125
.\AntEditor.cmd --project $project --preferences=shortcuts
.\AntEditor.cmd --project $project "--quick-find=mesh:Cargo folder:Obstacles"
.\AntEditor.cmd --project $project "--filter-actors=type:mesh material:Bronze"
.\AntEditor.cmd --project $project --place-preview=Arch --show-grid
.\AntEditor.cmd --project $project --light-mixer --select-actor=Sky --solo-light
.\AntEditor.cmd --project $project --select-actor=Camera --pilot-camera=2.39:1
.\AntEditor.cmd --project $project --inspect-asset=asset://Game/Starter/Bronze.antmat --studio-shape=box --studio-light=warm
.\AntEditor.cmd --project $project --inspect-asset=asset://Game/Starter/Bronze.antmat --material-in-level
.\AntEditor.cmd --project $project --inspect-asset=asset://Game/Starter/AlloyNormal.anttex --texture-native
.\AntEditor.cmd --project $project --motion-path
```

Use `--hide-grid` to hide the construction grid. Pick a camera with `--select-actor` when using `--pilot-camera`. The optional frame formats are `16:9`, `2.39:1`, `4:3`, `1:1` and `9:16`. For a material, `--studio-shape=selected` needs one selected mesh actor. Use `--motion-path` after recording a sequence. Add a selected actor to focus its track. The path and playback modes use separate views.

### Capture a frame without a visible window

```powershell
.\AntEditor.cmd --project "$HOME\AntProjects\Runner\Runner.antproject" --render-hidden --rhi=d3d12 --rhi-validation=required --max-frames=96 --window-size=1600x900 --frame-report --window-capture=workspace.ppm
.\AntEditor.cmd --project "$HOME\AntProjects\Runner\Runner.antproject" --render-hidden --rhi=d3d12 --max-frames=96 --screenshot --capture-cover
```

The first command captures the complete window. Substitute `--viewport-capture=scene.ppm` for a raw viewport readback. The second command writes a PNG under `Saved/Screenshots` and replaces the local project preview in `Saved/Editor/ProjectCover.png`. These two export switches need a rendered project, D3D12, a hidden window and at least four frames. In an interactive session use **F9** for the screenshot or **Ctrl+F9** for the cover.

The JSON frame report separates surface draws, instanced draws and objects, visibility and selection draws. `programPipelines` reports per-device reuse. For a diagnostic comparison, `--no-pipeline-cache` disables that reuse for the current run. Repeated `--smoke-asset=asset://Root/Path` switches exercise transitions between the level and asset editors in a bounded hidden D3D12 run. Each stop lasts 20 frames. Set the frame limit to at least 20 times the number of assets plus 40 frames.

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
