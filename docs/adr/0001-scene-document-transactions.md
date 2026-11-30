# Scene documents and edit transactions

AntEditor and its command-line runner share one `EditorSceneDocument` per project session. Actor and component IDs identify authored objects. A runtime handle identifies one instance in the live World. An editor selection resolves its authored ID again after a structural change.

Unreal's scoped transactions informed the boundary around one user action. Godot's per-scene undo histories informed the decision to keep selection, undo state and the clean savepoint with the active document. [Unreal Engine FScopedTransaction](https://dev.epicgames.com/documentation/unreal-engine/API/Editor/UnrealEd/FScopedTransaction?lang=en-US) · [Godot EditorUndoRedoManager](https://docs.godotengine.org/en/stable/classes/class_editorundoredomanager.html)

## Editing and replay

A command changes a private scene description. Reflection checks editable fields and value types. Ordinary value edits update the existing live object and retain its runtime handle. Structural or asset changes instantiate a private World and bind its dependencies. World and asset commit permits publish the matching state together. Failed validation leaves the visible scene, selection and history available for the next command.

Undo entries retain the differing span of the canonical UTF-8 scene text and both selection IDs. A group stores a single reversible change. A successful divergent edit removes the redo branch. The history retains up to 128 changes and 16 MiB of accounted entry storage. A change too large for this budget is rejected before publication. The clean fingerprint survives history eviction. Opening another scene starts a new history.

Canonical scene validation and encoding cost time proportional to scene size. Structural publication rebuilds the authoring World. This choice keeps the current small-scene workflows deterministic and testable. A larger-world editor can extend the same command API with typed inverse operations and incremental scene publication.

## Files and concurrent writers

The startup scene comes from the project descriptor. A native v2 scene carries its identity and typed references in the file. An existing `.antmeta` retains authority over asset identity. Legacy scenes with a persistent asset ID migrate deterministically when opened. The first explicit save writes v2.

Save compares the prepared file's baseline against the bytes originally opened and validates the written bytes before atomic replacement. Registry and dependency publications are prepared before changing the filesystem. An uncertain storage outcome keeps the document dirty and requires reopening or saving a copy. Save As installs a new file in a project content root. A fork receives a new scene ID and remaps actor, component, selection and internal reference IDs. The first save of a newly created document preserves its IDs.

Recovery snapshots live under `Saved/Recovery` in the project. Separate sessions have separate files. Restoring a snapshot opens a dirty untitled document. Saving the restored copy leaves the original scene available.

## Entry points

- `EditorSceneDocument.h` in AntEditor exposes selection, storage, reflected edits, structural commands and transactions.
- `SceneAssetServices.h` in Serialization composes the shared importer, dependency extraction and legacy migration.
- `SceneDocumentPublication.cpp` binds the staged World's renderer handles and pairs asset publication with World replacement.
- The headless command protocol uses the same document methods as the desktop editor. [Command-line examples](../architecture/editor-command-line.md)
