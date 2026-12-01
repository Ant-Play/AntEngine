# Authoring, rendering and staging a project

[Phase 2 gallery](../../Samples/Phase2Gallery/README.md) is a complete editable project. It includes a self-describing crate prefab, three placed instances, material overrides, an authored camera, directional shadows, a sky and compiled runtime motion. Its command batch can recreate the scene in an empty project with the same content roots.

## Editor and prefabs

Open the project with `AntEditor.exe --project <Gallery.antproject>`. The hierarchy and inspector use the same document as JSON automation. Create a prefab from an actor hierarchy, place instances from the asset browser, then use the prefab inspector to inspect, revert or apply an override. Refresh an instance after changing its template externally. Apply publishes the updated template and the affected open instances together. Undo verifies the expected on-disk template before changing it.

The document keeps the rendered actors expanded and stores a template ID, revision, template-to-instance object map and explicit override keys. Source templates own their component hierarchy. The current override surface covers reflected properties and asset assignments. [JSON command reference](editor-command-line.md)

The viewport's Lighting view menu exposes Lit, Lighting only, Shadow map, Normals, Shadow factor and Selection. The last view marks the renderer proxy corresponding to the selected actor. A `SkyLightComponent` provides two hemisphere colors and intensity independently of direct light. A `DirectionalLightComponent` can enable shadows and set resolution, comparison bias, slope bias and normal offset. Older scene-v2 lights load the new opt-in fields from registered defaults.

## Game and stage

Save the active scene and select **Play Saved Scene** or **Save and Play** in the editor. The editor cooks the active scene and launches its own game process. Its progress and any cook or play error appear in the editor. Command-line callers can use `AntEditor --project=<project> --stage=<new-directory> --run-staged` or invoke the tools directly.

In a Visual Studio x64 developer shell, configure and build the standalone Release tools from the repository root:

```powershell
cmake --preset windows-msvc-stage
cmake --build --preset windows-msvc-stage
$tools = '.\out\build\windows-msvc-stage\RuntimeTools'
& "$tools\AntCook.exe" '--project=Samples/Phase2Gallery/Gallery.antproject' '--stage=G:/GalleryStage'
& 'G:\GalleryStage\AntRuntime.exe' --rhi=d3d12
```

Use an existing parent directory and a new stage name for each publication. Pass `--scene=asset://Game/Scenes/Gallery.antscene` to cook a saved scene other than the startup scene. The static-CRT Release preset builds the native executables for distribution. Cook resolves the reachable scene, prefab, material, mesh, texture and script assets, validates the resulting game data and publishes the package. Source paths and source hashes stay with the separate cook report. The game uses a manifest of relative files, permanent IDs, versions, SHA-256 digests and dependencies. Windows' D3D12 system runtime and a compatible graphics driver are required for rendering.

`AntRuntime --validate-only` verifies a package. `AntRuntime --rhi=null --frames=3` returns a bounded frame and script receipt. `--rhi=d3d12 --rhi-validation=required --frames=3 --frame-report` adds a versioned JSON record containing the adapter, primitives, visible and culled objects, surface and shadow draws, proxy bytes and compiled graph. The same `--frame-report` flag works on AntEditor. Runtime reads its stage relative to the executable, so the working directory can be elsewhere.

An `.antscript` source starts with `AntScript 1`. Each line associates a lifecycle event with a supported typed binding. `BeginPlay TranslateRoot 0 0 0.02` performs an event displacement. `Tick MoveRootPerSecond 1 0 0` applies a velocity using elapsed seconds. `Tick RotateRootPerSecond 0 0 22` rotates around Z at 22 degrees per second. AntCook compiles the event/binding table and AntRuntime executes the resulting validated bytecode through reflected scene transforms.

## Graphics contracts

The renderer keeps a scene proxy per placed primitive and follows a bounded World change journal. Slow readers and bulk replacements request a fresh snapshot. Mesh and material resources can be shared across proxies. Each view gets a stable visible list and immutable draw packets. Graph callbacks retain resources through recording, and the queue retires the submitted native references after the fence. This split takes inspiration from Unreal's retained mesh draw pipeline. [Unreal Engine mesh drawing pipeline](https://dev.epicgames.com/documentation/unreal-engine/mesh-drawing-pipeline-in-unreal-engine)

RenderGraph compiles declared raster, compute and copy access, checks dependencies, schedules pass order, materializes transient resources over their live intervals and applies import/export transitions. Raster and compute encoders validate pipeline, resource and range access before recording commands. The initial compute pipeline fills a declared range of a uint32 storage buffer. D3D12 records barriers and recycles descriptor/upload pages by fence. NullRHI enforces the same recording contracts on the CPU. [D3D12 resource barriers](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12)

`AntShaderBuild` compiles the built-in variants and checks reflection against constant-buffer layouts, vertex inputs, bindings, permutation keys and thread-group sizes. The game reads `Shaders/AntBuiltin.ashlib`. Albedo is sampled as color, and normal and packed occlusion/roughness/metallic textures are linear data. Roughness uses G and metallic uses B, following the glTF convention. The first lighting implementation has one shadow-casting directional light, a hemisphere environment and an orthographic shadow map. [glTF material specification](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#materials)

## Measuring changes

Run `ctest -C RelWithDebInfo -R "AntRendererScale|AntPrefabAuthoringScale" -V` in an optimized build. The renderer fixture and reference limits are checked in. The editor benchmark separately measures open, place, delete, undo, save and reopen for 10, 100 and 1,000 instances, including the scene byte count and process peak working set. The measurements distinguish per-frame renderer work from document-wide authoring operations. [Renderer reference budget](../../tests/Renderer/ScaleBudget.json)
