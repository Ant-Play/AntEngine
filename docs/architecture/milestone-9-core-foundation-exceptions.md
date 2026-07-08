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
| `engine/Runtime/Scene/Public/StaticMeshComponent.h` | `Ant::SharedPtr<const StaticMeshAsset>`, `Ant::SharedPtr<const MaterialAsset>` | Transitional authoring/runtime asset references before AssetRegistry-lite provides stable asset handles. | Replace with `AssetHandle` or soft asset references in M9 Project And AssetRegistry-lite. |
| `engine/Runtime/Renderer/Public/RenderScene.h` | `Ant::SharedPtr<const StaticMeshAsset>`, `Ant::SharedPtr<const MaterialAsset>` | Renderer sync keeps a local transitional shared asset view while renderer resources are rebuilt. | Replace with asset handles plus renderer-side resource cache in M9/M12. |
| `engine/Runtime/Asset/Public/MaterialAsset.h` | `Ant::SharedPtr<const TextureAsset>` | Transitional material texture reference before asset handles and soft references exist. | Replace with texture asset handle or soft texture reference in M9 Project And AssetRegistry-lite. |
| `engine/Editor/AntEditor/Public/EditorAssetBrowserModel.h` | `Ant::SharedPtr<const StaticMeshAsset>` | Editor asset-browser loads mesh assets for preview/use before project asset handles exist. | Replace with editor asset handles or document references in M9 Project And AssetRegistry-lite. |
