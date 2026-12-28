# Diffuse bounce reference

`RestaurantBounceReference.blend` contains the receiver, the colored offscreen panel, the movable blocker, and the orthographic camera used by `AntDynamicLightingProof`. The reference reflects the X axis to preserve Ant's left-handed camera projection in Blender. The white receiver faces away from the directional light. The colored panel is outside the camera projection and faces both the source and the receiver. The world is black.

The Blender script regenerates the editable source and renders red, green, light-off, blocker-away, and blocker-moved variants through Cycles. It writes 32-bit scene-linear EXR images and the 5 × 5 region-of-interest samples to the designated output directory.

```powershell
& 'G:\Blender\blender.exe' --background --factory-startup --python-exit-code 1 `
  --python 'G:\AntEngine\Samples\AlderCreek\SourceArt\Reference\RenderBounceReference.py' -- `
  'G:\AntEngine\out\m28-m35\cycles-bounce-reference' `
  'G:\AntEngine\Samples\AlderCreek\SourceArt\Reference\RestaurantBounceReference.blend' 256
```

Run `AntDynamicLightingProof` with an output directory for its D3D12 readbacks. Compare the resulting linear debug PPMs with the Cycles samples using `CompareBounceReference.py`. The report includes RGB region means, per-pixel RMSE, relative error on the dominant channels, and the blocked-to-unblocked energy ratio. The reference captures use the same normalized coordinates, material factors, and directional light energy in both renderers.

```powershell
python 'G:\AntEngine\Samples\AlderCreek\SourceArt\Reference\CompareBounceReference.py' `
  --cycles 'G:\AntEngine\out\m28-m35\cycles-bounce-reference\cycles-reference.json' `
  --native 'G:\AntEngine\out\m28-m35\dynamic-lighting-proof' `
  --report 'G:\AntEngine\out\m28-m35\cycles-bounce-reference\native-comparison.json'
```

## Printworks reimport and wire readback

`VerifyAuthoring.py` prepares a scratch Ant project from the editable Printworks, Orpheum, and Redbird sources. It opens an edited Printworks gate prefab in a live `EditorContext`, publishes successive Blender exports through the same importer and rescan used by AntEditor, and checks that undo, redo, authored references, and the saved scene bytes survive. The test records both imported UUIDs and SHA-256 digests for native payloads and metadata sidecars.

Build `AntAlderCreekAuthoringProof`, `AntImport`, and `AntEditor` in the same configuration. Pass the built tools directory and the path to the proof executable to `VerifyAuthoring.py`. `--variants` optionally reuses Blender variants previously saved by `BuildAuthoringVariants.py` from the same Printworks source digest.

The native proof writes cutout and opaque controls as D3D12 PPM files. Its JSON records front and back coverage, minification, tangent sign against native normal mip samples, and cutout transmission in the ordinary and virtual directional shadow paths. The calibrated main-pass quad uses the packed textures and authored parameters from the native Printworks wire material. The proof also verifies UV tangent and bitangent orientation on the imported gate faces before and after mirroring.
