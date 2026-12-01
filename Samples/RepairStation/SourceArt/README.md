# Repair Station source art

`StationKit.gltf` contains twelve original equipment models, with stable `extras.antId` keys. `Technician.glb` contains the T-07 mobile repair robot, its 11-joint skin and the `Idle` and `Service Walk` clips. The glTF may be opened for editing in a tool that supports glTF 2.0. External binary data and four material PNG maps are in this directory.

`StationEnvironment.png` is a 512×256 linear equirectangular reflection map. It represents a cold overhead skylight, amber service strips and their floor bounce. The assembler imports it with `AntImport --linear` and binds the resulting texture to the sky light in both scenes.

Run `python Samples/RepairStation/Tools/BakeSourceArt.py` from the repository root to regenerate the original geometry and texture fixtures. The tool requires Python's standard library. It prints each mesh key, local Ant bounds in meters, and material section count. Each station model is centered for placement. The technician is grounded at local Z zero, and faces Ant +X. The door hinges are authored on its negative Y edge.

`python Samples/RepairStation/Tools/AssembleStation.py --project-root <project-directory> --tools <build-directory>` imports the equipment and rebuilds the two playable scene documents. The tool copies this source directory into an empty project, resolves assets through the AntImport receipts, and opens and saves both scenes through AntEditor CLI. Run `AssembleStation.py --layout-only` to inspect the static colliders, stable scene/actor IDs, and service-panel approach positions.

The geometry, textures, and animations are generated solely from this repository's source. The repository MIT license applies. There are no third-party art dependencies.
