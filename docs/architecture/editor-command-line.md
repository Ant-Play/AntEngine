# Editing a scene with AntEditor

## Start a project

Choose **File → New Project** or pass a descriptor filename to the same project service.
Use an empty directory or a new directory under a writable parent.

```powershell
AntEditor.exe --new-project "G:\Projects\Garden\Garden.antproject"
```

The template includes `Content/Scenes/Startup.antscene` with an active camera and declares it as the project startup scene. From the editor, choose **File → New** for an empty authoring document. Use **Save As** under `Content` to keep it as a separate scene.

## Run scene commands

Pass a UTF-8 JSON file to AntEditor to edit a project without opening a window. The desktop editor and command runner both open the project's `StartupScene` through `EditorSceneDocument`. A project without a startup scene opens with an empty, untitled scene.

```powershell
AntEditor.exe --project "G:\Projects\Garden\Garden.antproject" --scene-commands "edit.json"
```

The command file path is relative to the process working directory. Scene paths can be project-relative, absolute, or an `asset://` path. Save inside a project content root, using the `.antscene` extension.

This batch creates a camera rig, edits its field of view, and saves a new scene.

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
| `create-actor`, `create-mesh-actor` | Supply `label` or `asset`, respectively. For example, use `"asset":"asset://Game/Meshes/Triangle.antmesh"`. |
| `duplicate-actor`, `delete-actor`, `rename-actor` | `target`. Renaming also takes `label`. |
| `add-component`, `remove-component` | Add to an actor `target` with a reflected `type`. Remove using the component's own `target` ID. |
| `reparent-component` | Component `target` and `parent`. Use `null` to detach. |
| `set-transform` | Actor `target` and `value` with one or more of `location` (XYZ), `rotation` (quaternion XYZW), and `scale` (XYZ). Omitted fields keep their current values. |
| `set-property` | Object `target`, property `name` and JSON `value`. The reflected type determines how to decode the value. |

Property values use JSON booleans, integers, numbers and strings. Vectors, quaternions and linear RGBA colors use numeric arrays. A transform property requires all three transform fields. Asset references take an asset path or a serialized asset reference. Object references take a GUID or alias. Use `null` to clear a reference where the property allows it.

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

`AntEditor.exe --scene-command-schema` prints the JSON schema, command capabilities, example input and error codes. Call `types`, `assets`, and `list` to discover reflected property types, registered assets and authored object IDs.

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

## Run the authoring benchmark

Build `AntPrefabAuthoringScale` in `RelWithDebInfo` or `Release`. The production fixture uses 1,000 two-component prefabs with shared mesh, material, and texture content. Each operation records at least 30 measured samples after three warmups. The JSON includes p50, p95, max, operation phase timings, affected objects, and undo memory. `--enforce-budgets` returns exit code 2 after emitting the report if a 1,000-instance operation exceeds its budget.

```powershell
AntPrefabAuthoringScale.exe --instances 1000 --production --samples 30 --seed 57721 --scratch G:\AntEngine\out --output G:\AntEngine\out\prefab-scale.json --enforce-budgets
```
