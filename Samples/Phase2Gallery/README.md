# Phase 2 gallery

Open `Gallery.antproject` in AntEditor. Three crates share one prefab. One overrides the teal ceramic material with copper. Two crates and the display plinth are in view, while a third crate lies outside the camera frustum. The directional light casts shadows onto the plinth and the sky component supplies hemisphere lighting. Each instance inherits the Pulse script and rotates at 22 degrees per second during play.

![GPU readback of the authored teal ceramic and copper crates](preview.png)

The checked-in `BuildGallery.json` contains the authoring commands. The `AntPhase2Gallery` process test copies the native mesh, textures, materials and script into an empty project, recreates the scene and prefab through the editor, cooks the dependency closure, renames the source directory and launches the relocated runtime under both NullRHI and D3D12. It verifies the material override, per-frame draw count, script events and root motion. The runtime package and machine-readable receipts are recorded under the build tree's `tests/phase2-gallery/<configuration>/result`.
