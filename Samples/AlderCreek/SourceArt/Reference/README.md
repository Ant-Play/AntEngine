# Diffuse bounce reference

> Historical production notes. For current setup, import and play instructions, see the [Alder Creek guide](../../README.md).

`RestaurantBounceReference.blend` contains the receiver, the colored offscreen panel, the movable blocker, and the orthographic camera used by `AntDynamicLightingProof`. The reference reflects the X axis to preserve Ant's left-handed camera projection in Blender. The white receiver faces away from the directional light. The colored panel is outside the camera projection and faces both the source and the receiver. The world is black.

The Blender script regenerates the editable source and renders red, green, light-off, blocker-away, and blocker-moved variants through Cycles. It writes 32-bit scene-linear EXR images and the 5 × 5 region-of-interest samples to the designated output directory.

## Printworks reimport and wire readback

`VerifyAuthoring.py` prepares a scratch Ant project from the editable Printworks, Orpheum, and Redbird sources. It opens an edited Printworks gate prefab in a live `EditorContext`, publishes successive Blender exports through the same importer and rescan used by AntEditor, and checks that undo, redo, authored references, and the saved scene bytes survive. The test records both imported UUIDs and SHA-256 digests for native payloads and metadata sidecars.

The native proof writes cutout and opaque controls as D3D12 PPM files. Its JSON records front and back coverage, minification, tangent sign against native normal mip samples, and cutout transmission in the ordinary and virtual directional shadow paths. The calibrated main-pass quad uses the packed textures and authored parameters from the native Printworks wire material. The proof also verifies UV tangent and bitangent orientation on the imported gate faces before and after mirroring.
