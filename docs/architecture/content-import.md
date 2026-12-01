# External content import

The asset browser and `AntImport` use `Ant::ContentImport::Import`. Importers read the DCC files and publish ordinary Ant native assets. Stage only needs the native mesh, texture, and material readers.

```powershell
AntImport --source Samples/RepairStation/SourceArt/StationKit.gltf --destination Samples/RepairStation/Content/StationKit --asset-prefix asset://Game/StationKit
```

The destination's folder suffix must match the path in `--asset-prefix`. It must be under an existing content root. Use the same destination for subsequent imports and pass the source's current path, including if the source was moved. The command writes JSON to standard output with `Published`, `Assets`, `InputDependencies`, and `Error`. Exit status 0 indicates publication, 1 indicates an import failure, and 2 indicates invalid command arguments. Each published asset reports its `Key`, `Locator`, `Id`, native `File`, logical `AssetPath`, `Type`, and `DisplayName`.

## Format support

| Input | Supported in this release | Boundaries |
| --- | --- | --- |
| glTF 2.0 and GLB 2.0 | Default scene, the first scene if unspecified, or root nodes from a file without scenes. Each traversed mesh node produces an asset. Relative local buffers and PNGs, supported base64 data URIs, or GLB BIN buffer and PNG buffer views. | Required extensions, compressed geometry, sparse accessors, morphs, non-triangle modes, and remote URIs are rejected. External inputs must resolve within the source directory. Camera and light nodes do not produce assets. |
| Triangle meshes | Indexed and sequential triangles, multiple primitives and material slots, float positions and normals, supplied float tangents, float or normalized unsigned UV0. The importer generates flat normals and computes tangents when UVs are available, splitting vertices with mirrored handedness. | Only `TEXCOORD_0` is authored into Ant vertex data. Unsupported vertex attributes such as custom attributes and vertex colors are omitted. Maximum one million imported vertices and indices per mesh. |
| PBR materials | Opaque single-sided metallic-roughness materials, base color, emissive factor, normal scale, and occlusion strength. Material section references are recorded in mesh payloads and sidecars. Ant packs separate occlusion and metallic-roughness PNGs of matching dimensions into ORM. | Alpha modes other than opaque, double-sided materials, emissive maps, texture transforms, and non-repeat wrap modes are rejected. Imported textures use the renderer's repeat/trilinear sampler. |
| PNG | Windows Imaging Component decodes to RGBA8. Base color uses sRGB and the normal and ORM slots use linear sampling. Mips down to 1 by 1 are generated in the applicable color space. Standalone PNG uses sRGB unless `--linear` is provided. | Windows source decoder. PNG size limit is 8192 by 8192. PNG profiles and authoring mip chains are not imported. |
| glTF skins and clips | Four bone influences, up to 64 joint and ancestor transforms, inverse bind matrices, translation, rotation, and scale channels with LINEAR and STEP interpolation. Two clips can run at independent times and blend local joint transforms. | Joint hierarchy nodes use TRS. Static mesh node animation, cubic splines, and additional influence streams are outside this release. |

The importer maps glTF `(x,y,z)` to Ant `(-z,x,y)` with one Ant unit per meter. It bakes static node transforms, reverses the triangle winding when the combined basis and node transforms change handedness, and adjusts tangent signs. Place an imported static node in Ant around the baked origin, or author it in a centered source scene for free placement. A skinned mesh uses its inverse-bind and joint transforms and does not bake the mesh node transform. Normal maps use the tangent frame supplied by the geometry. Legacy `ANTMESH 1/2` and `ANTTEX 1` remain readable alongside `ANTMESH 3` and `ANTTEX 2`.

## Reimport identity

A DCC author can put a unique `extras.antId` string on a mesh node, material, or image. A mesh node uses its mesh's `extras.antId` as a fallback. The keys for persistent IDs are `mesh:<id>`, `material:<id>`, `texture:srgb:<id>`, and `texture:linear:<id>`. Generated ORM combinations use the owning material's identity with `texture:orm:`. The `import.antimport.json` record preserves product UUIDs, filenames, source paths, checksums, importer version, and settings. Source files may be moved or renamed while the asset group stays in place.

For exported elements without IDs, the matcher uses unique content signatures, then unique names. Source array indices are locators for the current translation and can change when elements are moved. When a match is ambiguous, use the candidate UUIDs in the diagnostic and pass a JSON mapping with `--map`. A mapping can also declare a locator as a new asset.

```json
{
  "mesh:1": "11111111-2222-3333-4444-555555555555",
  "mesh:3": "new"
}
```

Resolve ambiguity before the import can replace existing files. Publication stages a complete candidate outside the scanned content tree, verifies source snapshots, and restores the prior directory if installation fails. An interrupted operation can leave an `.antimport-backup-*` or `.antimport-lock-*` directory beside the content root. Check that the import process has exited before restoring the backup or clearing the lock. Import groups are owned by the importer. Keep authored overrides as separate assets or scene properties, since unmanaged files inside the import group cause reimport to stop.

The editor's rescan refreshes changed native payloads while keeping loaded handles, unsaved scene edits, and undo history. A material can bind an imported texture added in the same reimport, and a mesh can gain or lose material sections. Rescan prepares the new dependency graph before replacing any live payload, then retires unused dependencies. If a removed asset still has an independent owner, rescan reports the affected path and keeps the live asset state until that owner releases it.
