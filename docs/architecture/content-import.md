# External content import

Open [AntEditor.cmd](../../AntEditor.cmd) at the repository root. In the project browser, create a project or open its `.antproject` file. Choose **Asset Browser → Import...**. Enter the source file in **glTF, GLB, or PNG** and a dedicated directory such as `Content/Studio` in **Project content directory**. Check **Linear PNG** only for linear data. Press **Import**.

The asset browser and `AntImport` use `Ant::ContentImport::Import`. Importers read the DCC files and publish ordinary Ant native assets. Stage only needs the native mesh, texture, and material readers.

Blender can supply an editable source collection through its glTF exporter and the same native import service. The pressure-regulator sample includes its packed source textures, an editable Ant scene workflow, and a reimport check against D3D12 frames. [Blender asset workflow](../../Samples/BlenderAssetLab/README.md)

For automation, build the tools as described in the [build guide](../build.md). Here is the equivalent of importing the included linear environment into a fresh project. Run from the repository root and supply the directory that contains your `.antproject` file.

```powershell
$projectRoot = Read-Host 'Absolute project directory, without quotes'
.\out\build\windows-vs2026\programs\AntImport\RelWithDebInfo\AntImport.exe --source Samples\RepairStation\SourceArt\StationEnvironment.png --destination "$projectRoot\Content\Studio" --asset-prefix asset://Game/Studio --linear
```

The destination's folder suffix must match the path in `--asset-prefix`. It must be under an existing content root. Use the same destination for subsequent imports and pass the source's current path, including if the source was moved. The command writes JSON to standard output with `Published`, `Assets`, `InputDependencies`, and `Error`. Exit status 0 indicates publication, 1 indicates an import failure, and 2 indicates invalid command arguments. Each published asset reports its `Key`, `Locator`, `Id`, native `File`, logical `AssetPath`, `Type`, and `DisplayName`.

## Format support

| Input | Supported in this release | Boundaries |
| --- | --- | --- |
| glTF 2.0 and GLB 2.0 | Default scene, the first scene if unspecified, or root nodes from a file without scenes. Each traversed mesh node produces an asset. Relative local buffers and PNGs, supported base64 data URIs, or GLB BIN buffer and PNG buffer views. | Required extensions, compressed geometry, sparse accessors, morphs, non-triangle modes, and remote URIs are rejected. External inputs must resolve within the source directory. Camera and light nodes do not produce assets. |
| Triangle meshes | Indexed and sequential triangles, multiple primitives and material slots, float positions and normals, supplied float tangents, float or normalized unsigned UV0. The importer generates flat normals and computes tangents when UVs are available, splitting vertices with mirrored handedness. | Only `TEXCOORD_0` is authored into Ant vertex data. Unsupported vertex attributes such as custom attributes and vertex colors are omitted. Maximum one million imported vertices and indices per mesh. |
| PBR materials | Metallic-roughness materials with opaque or masked coverage, double-sided surfaces, and explicit thin glass. Base color, emissive factor, normal scale, and occlusion strength are supported. Ant packs separate occlusion and metallic-roughness PNGs of matching dimensions into ORM. | `BLEND` requires `extras.antThinGlass`. The importer rejects emissive maps, texture transforms, and non-repeat wrap modes. Imported textures use the renderer's repeat/trilinear sampler. |
| PNG | Windows Imaging Component decodes to RGBA8. Base color uses sRGB and the normal and ORM slots use linear sampling. Mips down to 1 by 1 are generated in the applicable color space. Standalone PNG uses sRGB unless `--linear` is provided. | Windows source decoder. PNG size limit is 8192 by 8192. PNG profiles and authoring mip chains are not imported. |
| glTF skins and clips | Four bone influences, up to 64 joint and ancestor transforms, inverse bind matrices, translation, rotation, and scale channels with LINEAR and STEP interpolation. Two clips can run at independent times and blend local joint transforms. | Joint hierarchy nodes use TRS. Static mesh node animation, cubic splines, and additional influence streams are outside this release. |

The importer maps glTF `(x,y,z)` to Ant `(-z,x,y)` with one Ant unit per meter. It bakes static node transforms, reverses the triangle winding when the combined basis and node transforms change handedness, and adjusts tangent signs. Place an imported static node in Ant around the baked origin, or author it in a centered source scene for free placement. A skinned mesh uses its inverse-bind and joint transforms and does not bake the mesh node transform. Normal maps use the tangent frame supplied by the geometry. Legacy `ANTMESH 1/2` and `ANTTEX 1` remain readable alongside `ANTMESH 3` and `ANTTEX 2`.

glTF samples texture V down from the upper-left image origin and represents positive tangent-space Y in the green channel. The importer keeps authored tangent frames through basis conversion. Generated tangent frames for glTF use the negative texture V derivative for the green direction.

Thin panes use `alphaMode: "BLEND"` with `extras.antThinGlass: true` on the glTF material. By default Ant imports these materials as `AntMaterial 5` with `AlphaMode = THIN_GLASS`. Base color alpha controls the pane tint contribution and the reflected layer becomes stronger at grazing angles. Use ordinary mesh geometry and textures for windows and doors. The renderer depth-tests their sorted transparent surfaces against the opaque scene, and GI and shadow queries pass through the panes.

The following optional glTF material properties enable the R18 transmission and surface effects. The same names with the `ant` prefix removed are the serialized material and instance fields. A non-default value writes `AntMaterial 12`. An override of any of these fields writes `AntMaterial 13`.

| Property | Default and range | Use |
| --- | --- | --- |
| `antGlassThickness` | 0 m, [0, 1] | For a marked transparent shell, a positive value displaces the transmitted view using the surface normal and optical path. Use one shell per interface pair. |
| `antGlassIor` | 1.5, [1, 2.5] | Refractive index relative to air, for example 1.333 for a water surface. |
| `antSurfaceRipple` | 0, [0, 1] | Procedural normal slope on a liquid disc. Map the centre to (0.5, 0.5) and the rim to a radius of 0.5 in UV space. |
| `antVaporDensity` | 0, [0, 1] | Animate the opacity of a marked transparent ribbon. U spans its width, glTF V runs from 1 at the base to 0 at the top. |

The importer rejects optical thickness and vapor on the same material. It also rejects thickness, non-default IOR and vapor without thin-glass coverage. A view with temporal radiance and visible refractive surfaces copies opaque color and depth once before drawing glass. Sampling is bounded by the viewport and foreground depth. A view without that buffer retains ordinary pane compositing. Other transparent surfaces are absent from the refracted image. See [Redbird verification](../../Samples/AlderCreek/SourceArt/Parlor/README.md).

For opaque and masked materials, optional glTF material extras `antDiffuseWrap` and `antFabricSheen` accept numbers in [0, 1]. The Blender exporter reads these custom properties on the material. Wrap broadens the direct diffuse response near the terminator. Sheen adds a tint at grazing angles. Both default to zero. Thin glass rejects nonzero wrap or sheen. A base material using either property writes `AntMaterial 8`, and a material instance overriding either writes `AntMaterial 9`. In an instance, explicitly overriding a field to zero disables the inherited effect. Older material versions still load with both effects off.

The `KHR_materials_specular` material extension accepts a constant `specularFactor` in `[0, 1]` and a constant nonnegative linear RGB `specularColorFactor`. The base factor and color both default to 1. Nondefault values are saved as `SpecularFactor` and `SpecularColor` in `AntMaterial 5`. The material instance format supports both fields as separate overrides. The importer reports the material and property path for unsupported specular textures and extensions.

AntImport accepts [KHR_materials_emissive_strength](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_materials_emissive_strength) on a glTF material. It multiplies the linear `emissiveFactor` by the constant `emissiveStrength` before saving the material. The multiplier defaults to 1, permits zero and preserves radiance above 1. Negative values, nonnumeric values and values outside the finite float32 range fail import. Emissive textures remain unsupported.

## Merged Blender skins

Set `antMergeSkin` to `true` and assign a persistent string `antId` on the collection to merge its mesh parts into one skinned glTF node. An optional `antName` controls the exported display name. `ExportToAnt.py` uses the explicitly selected collection or a marked top-level `Export` collection. The Blender source keeps its editable parts, materials, textures, and armature actions.

The collection needs one armature. Every mesh uses that armature through an Armature modifier, and meshes with UVs use the same render UV layer name. Bake shape keys and modeling modifiers into the parts before export. The temporary mesh incorporates part transforms, triangulates n-gons, and keeps the four strongest normalized deform weights per vertex. The bridge samples active and stashed actions into separate linear glTF clips. The same export is available through `--glb-only`.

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

## Rebuild an import group from an identity seed

Pass `--identity-seed=<file>` to `AntImport` to recreate a group's asset UUIDs and native basenames from source. The optional Blender bridge switch with the same name forwards it to the importer. Put the seed outside its generated group and keep the same logical asset prefix when restoring references from authored scenes. Copy `Key`, `Id`, `Type`, and `File` from each desired row in the existing `import.antimport.json`.

```json
{
  "FileVersion": 1,
  "Assets": [
    {"Key":"mesh:front-door","Id":"11111111-2222-4333-8444-555555555555","Type":"StaticMesh","File":"FrontDoor.antmesh"}
  ]
}
```

`File` is a portable ASCII basename with the native extension for its type. File and sidecar names must be unique after case folding. A legacy `locator:` entry additionally needs `Fingerprint` from the original manifest. A clean import uses its unique fingerprint and source kind to identify the payload, including after locator reorder. Give ambiguous sources authored `extras.antId` keys.

An existing group's IDs and basenames must agree with its seed and the importer's ordinary matching. A conflicting seed or locator mapping fails before publication. Source additions receive normal new IDs. The `UnusedIdentitySeedKeys` array reports seed entries with no current product when parts are removed or an unassigned guarded payload has changed. Seed files are recorded as import input dependencies.

## Preview virtual assets

Set `VirtualTexture` or `VirtualGeometry` to the string `true` in a native asset's `.antmeta` tags. The Blender import path carries the `antVirtualTexture` and `antVirtualGeometry` boolean extras into those tags. Texture sources need at least one mip dimension above 64 texels. Geometry sources use rigid static meshes. Enable `VirtualTextures` and `VirtualGeometry` as needed in the project's `Config/Rendering.json`.

AntEditor's D3D12 viewport shows regular surfaces while a tagged asset is pending. Ready assets use the same bordered texture pages, mesh clusters and shader bindings as a staged package. The viewport shows pending, ready and failed asset counts, and the editor log records failures. The preview cache lives under `Saved/DerivedData/VirtualPreview` in the project. Rescan after editing native content or import settings so the viewport resolves the new source.

AntCook publishes the verified page index and payload beside the conventional fallback under the asset's stage identity. Packages include only the fallback texture mip tail or coarsest mesh tiers in the immediate asset payload. The renderer reads and verifies requested ranges during traversal.

For a full-detail reference package, run the same Cook with `--full-resident` and a different stage directory. This stages the original native mesh and texture bytes under the same asset IDs. Cook records the render asset derivation independently in the cache key and provenance.
