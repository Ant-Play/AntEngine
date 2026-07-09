# Milestone 9.0 Core Foundation Ownership Exceptions

This document records every remaining `std` smart-pointer ownership exception
after M9.0 public API migration.

## Public Exceptions

No public Runtime or AntEditor ownership exceptions are allowed unless they are
listed here with a reason, owner, and removal trigger.

| Path | Symbol | Reason | Removal Trigger |
| --- | --- | --- | --- |

## Private Exceptions

Private implementation details may keep STL smart pointers when the ownership
does not cross a module boundary and when converting it would not improve M9.0
diagnostics. Public Runtime and AntEditor headers should end with no STL
smart-pointer exceptions.

| Path | Symbol | Reason | Removal Trigger |
| --- | --- | --- | --- |
| `engine/Runtime/RHI/Backends/D3D12RHI/Private/*` | private command queues, descriptor leases, frame-resource helpers, upload pages, mesh pipelines, default SRVs | Backend-internal lifetime is coupled to D3D12 fences, descriptors, and upload/page retirement and is not exposed through public Runtime headers. | Revisit during RHI 2.0 descriptor and lifetime work. |

## Transitional Ant Ownership Notes

These are not STL ownership exceptions. They document M9.0-era Ant pointer
choices that should become handle or soft-reference based in later milestones.

| Path | Symbol | Reason | Removal Trigger |
| --- | --- | --- | --- |
| `engine/Runtime/Renderer/Public/RenderScene.h` | `Ant::SharedPtr<const StaticMeshAsset>`, `Ant::SharedPtr<const MaterialAsset>` | Renderer sync keeps a local uploaded-resource cache after resolving `AssetHandle` through `AssetManager`; this pointer state is not persisted or exposed through Scene, Asset, or Editor browser APIs. | Move `RenderPrimitive`/`RenderScene` to a private renderer header or replace the cache key with renderer-owned resource handles in M12 render-scene cleanup. |
