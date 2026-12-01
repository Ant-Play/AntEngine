# Phase 2 delivery design

The reference workflow is one project that can be authored in AntEditor, queried and edited through JSON, rendered on D3D12, cooked and launched from a relocated directory. M10 at `88a21ef` supplies scene v2, stable object identity, transactions and recovery.

| Milestone | Design ownership | Acceptance |
| --- | --- | --- |
| M11 Prefab | A self-describing template owns template IDs. A placed actor owns scene IDs, a mapping back to the template, and typed overrides. Runtime can load the expanded scene. | Place two instances, override one, change and reapply the template, undo/revert, save and reopen. Missing references and incompatible overrides preserve the published document. |
| M12 Graph and RHI | Compiled pass dependencies, graph-scoped handles, explicit import/export states, bounded encoders and fence-aware resource ownership. | Reject illegal reads and stale handles, inspect the dependency graph, exercise actual backend transitions, queue submission and page reuse. |
| M13 Materials and shaders | Compile and validate shader artifacts at build time. Authored PBR parameters and texture slots flow through validated bindings to static mesh draws. | Render dielectric, metal, normals and emissive material variants; reject mismatched layouts and invalid artifacts. An installed runtime consumes compiled bytecode. |
| M14 Renderer scene | A World-owned bounded change journal feeds independent render consumers. Stable proxy IDs, shared mesh/material resources, cached bounds and reusable per-view visibility lists isolate the hot path from authoring storage. | Compare deterministic visible IDs in two views. Measure 10,000 primitives, 256 lights and a 1% dirty set, including no-change allocations, stale handles, update time and memory. |
| M15 Lighting | A directional shadow pass supplies a sampled depth map to the forward PBR pass. The environment contributes hemisphere lighting independently. Debug views expose surface normals, visibility and shadows. | Persist controls, compare lit, shadowed and ambient pixel output on D3D12, and inspect the producer/consumer dependency using NullRHI. |
| M16 Runtime and cook | AntCook resolves the scene's dependency closure and produces relocatable runtime data, bytecode and a hash manifest. AntRuntime owns game lifecycle and executes whitelisted script operations. | Launch a copied stage from another directory, observe script changes and rendered frames, reject incomplete, corrupt or escaping manifest entries. |

Development uses the G drive. Changes are built together after implementation, then reviewed and corrected against the same scene. Integration evidence includes Windows Debug and optimized builds, headless commands, renderer diagnostics, GPU measurements and runtime process results.

The completed configuration matrix, GPU readbacks, renderer timings and integration fixes are recorded in the [Phase 2 acceptance report](phase-2-closure.md).
