# Phase 2 acceptance

On December 1, 2026, the Windows x64 build completed the gallery workflow from an empty project through AntEditor authoring, GPU rendering, cook and a relocated game. The reference workstation used an Intel Core Ultra 7 265K, an NVIDIA GeForce RTX 5070 and driver 581.29. [Editable gallery and GPU capture](../../Samples/Phase2Gallery/README.md) · [Build and run the same workflow](phase-2-workflows.md)

## Verification

| Configuration or workflow | Result |
| --- | --- |
| Visual Studio 2026 x64 Debug | 68 of 68 CTest entries passed. The full-tracking allocation probe ran here. |
| x64 RelWithDebInfo | 71 passed, 1 skipped. The skipped allocation probe requires full memory tracking. The four optimized performance fixtures ran. |
| Release with memory tracking disabled | All 6 Core, Asset, Scene, Serialization, scene-v2 and Script suites passed. |
| 1,000-prefab regression | Eight consecutive runs each opened, placed, deleted, undid, saved and reopened. Each final document validated 1,001 instances and 100 overrides. |
| Editor and graphics | The desktop editor opened the generated project on D3D12 with validation required and presented three frames. Each frame drew three surfaces and four shadow casters, then composited the editor UI. |
| Packaged game | Release with static CRT. The package was moved outside both checkouts and the temporary source project was renamed. From an independent empty working directory, the runtime validated the manifest, presented three NullRHI frames and presented 24 D3D12 frames on the RTX 5070. |

The Core suite's real cross-volume atomic-replacement case skipped because the worktree and temporary files were both on G. The tested graphics backends were Windows D3D12 and NullRHI.

## Renderer and authoring measurements

The fixed-seed fixture synchronized 10,000 primitives and 256 lights, changed 100 actors per frame and culled two views. Over 64 measured frames after 12 warm-up frames, both idle and dirty synchronization made zero tracked engine or C++ heap allocations. The proxy payload occupied 6,549,632 bytes. Two-view visibility matched the independent reference set and hash. These CPU measurements used NullRHI. [Fixture and checked-in limits](../../tests/Renderer/ScaleBudget.json)

| Operation | Median | p95 |
| --- | ---: | ---: |
| Unchanged scene synchronization | 0.1 µs | 0.1 µs |
| Synchronization with 1% dirty actors | 64.1 µs | 71.7 µs |
| Culling both views | 221.3 µs | 261.5 µs |
| Resolving visible draw packets | 15.5 µs | 16.8 µs |

The optimized editor fixture measured a single 1,000-instance document with two components per instance. Open took 907 ms, placement 459 ms, delete 442 ms, undo 524 ms, save 608 ms and reopen 836 ms. Peak process working set after reopen was 142 MiB. Structural editor transactions still copy or validate document-wide state. [Authoring fixture](../../tests/Editor/PrefabAuthoringScale.cpp)

## GPU, scripts and cooked content

- D3D12 geometry and pixel readback produced a directional-light sample of 140, a shadowed sample of 0 and an ambient-only sample of 122 on the eight-bit channel. The shadow-factor debug view returned 255 and 0 at the independently selected lit and occluded positions. The shadow-map preview contained 64 distinct depth intensities. [Directional lighting test](../../tests/Renderer/DirectionalLightingProof.cpp)
- The 640 × 360 gallery readback contained 15,543 teal pixels on the left and 8,458 copper pixels on the right. All 230,400 pixels in the external Release package capture matched the checked-in preview. Four primitives participated in the shadow pass. Three were visible to the camera. [Native GPU capture](../../Samples/Phase2Gallery/preview.png)
- The runtime verified eleven manifest file entries covering the executable, the shader library and nine reachable assets. The descriptor also verified the manifest SHA-256. The standalone game loaded seven actors. Each of its three scripts began once, rotated its root on each of 24 ticks, then ended once. The two-pass graph submitted 168 draws and 24 presents. Its PE imports were Windows system libraries. [Runtime and cook workflow](phase-2-workflows.md)
- Independent optimized and Release shader builds, including entire input directories with LF and CRLF line endings, produced SHA-256 `82649c8baf58c54f239b52e277d3f0f25aa983e72fec34abc4383c301a6eb4af`. The shader builder checked reflected layouts before the renderer consumed the compiled bytecode. [Shader artifact tool](../../programs/AntShaderBuild/Main.cpp)

## Defects caught during integration

- A 1,000-instance run exposed duplicate component IDs. The old generator initialized a fresh 64-bit PRNG with one 32-bit seed per GUID. Windows now obtains 128 bits directly from the system RNG and stamps the UUID version and variant. Existing IDs still parse. Four threads generated 131,072 unique UUID-v4 values in the new regression. [GUID regression](../../tests/Core/GuidTests.cpp)
- Queue-idle resize held submitted backbuffers until their frame context was reused. Fence completion now retires those attachments. Native PIX labels use the optional Windows PIX runtime. Native tests cover delayed fences, resource retirement and a compute write followed by GPU readback. [D3D12 graph tests](../../tests/RHI/D3D12GraphTests.cpp)
- The first gallery capture showed the copper material nearly black under the sky. The forward shader now supplies the metallic specular environment contribution alongside diffuse hemisphere lighting. Pixel checks also exercise the normal and roughness bindings. [Material shader tests](../../tests/RHI/D3D12MaterialShaderTests.cpp)
- Valid deeply nested editor paths exceeded the Windows limit when atomic-save bookkeeping appended its suffix. The save path now uses compact private sibling names when needed. The Windows programs opt into long paths. [Atomic save and recovery regressions](../../tests/Core/AtomicFileWriterTests.cpp)

- Git line-ending conversion changed the shader cache key when the builder hashed raw sources. The builder now canonicalizes line endings for compilation and hashing of the main source and its includes. The compiler DLL identity still comes from its original bytes. [LF and CRLF regression](../../tests/RHI/ShaderArtifactLineEndings.cmake)
