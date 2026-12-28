#pragma once

#include "ActorHandle.h"
#include "RHIFrame.h"

#include "Math/Color.h"
#include "Math/Bounds.h"
#include "Math/Matrix.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <cstdint>
#include <array>
#include <map>
#include <tuple>
#include <vector>

namespace Ant::Asset
{
    class MaterialAsset;
    class StaticMeshAsset;
    class TextureAsset;
    struct VirtualAssetIndex;
}

namespace Ant::Render
{
    class MaterialRenderResource;
    class StaticMeshRenderResource;
    using VirtualTextureSources = std::array<Ant::SharedPtr<const Asset::VirtualAssetIndex>, 3>;

    struct RenderPrimitiveVirtualData
    {
        struct SectionTextures
        {
            std::size_t m_Section;
            VirtualTextureSources m_Textures;
            friend bool operator==(const SectionTextures&, const SectionTextures&) = default;
        };
        Ant::SharedPtr<const Asset::VirtualAssetIndex> m_Geometry;
        VirtualTextureSources m_Textures;
        std::vector<SectionTextures> m_SectionTextures;
        Ant::Math::Bounds m_LocalBounds;

        [[nodiscard]] std::size_t GetPayloadBytes() const noexcept
        {
            return sizeof(*this) + m_SectionTextures.capacity() * sizeof(SectionTextures);
        }
    };

    struct RenderPrimitiveKey
    {
        Ant::Scene::ActorHandle m_Actor;
        Ant::Scene::ComponentHandle m_Component;

        friend constexpr bool operator==(const RenderPrimitiveKey&, const RenderPrimitiveKey&) noexcept = default;
        friend constexpr bool operator<(const RenderPrimitiveKey& a, const RenderPrimitiveKey& b) noexcept
        {
            return std::tie(a.m_Actor.m_Index, a.m_Actor.m_Generation, a.m_Component.m_Index, a.m_Component.m_Generation) <
                   std::tie(b.m_Actor.m_Index, b.m_Actor.m_Generation, b.m_Component.m_Index, b.m_Component.m_Generation);
        }
    };

    struct RenderPrimitiveId
    {
        std::uint32_t m_Index = 0;
        std::uint32_t m_Generation = 0;
        std::uint64_t m_Epoch = 0;

        constexpr bool IsValid() const noexcept
        {
            return m_Generation != 0;
        }

        friend constexpr bool operator==(const RenderPrimitiveId&, const RenderPrimitiveId&) noexcept = default;
    };

    enum class RenderPrimitiveDirtyFlags : std::uint8_t
    {
        None = 0,
        Added = 1 << 0,
        Transform = 1 << 1,
        Resource = 1 << 2,
        Removed = 1 << 3,
        Material = 1 << 4,
    };

    constexpr RenderPrimitiveDirtyFlags operator|(
        RenderPrimitiveDirtyFlags lhs,
        RenderPrimitiveDirtyFlags rhs) noexcept
    {
        return static_cast<RenderPrimitiveDirtyFlags>(
            static_cast<std::uint8_t>(lhs) | static_cast<std::uint8_t>(rhs));
    }

    constexpr RenderPrimitiveDirtyFlags operator&(
        RenderPrimitiveDirtyFlags lhs,
        RenderPrimitiveDirtyFlags rhs) noexcept
    {
        return static_cast<RenderPrimitiveDirtyFlags>(
            static_cast<std::uint8_t>(lhs) & static_cast<std::uint8_t>(rhs));
    }

    constexpr bool HasDirtyFlag(
        RenderPrimitiveDirtyFlags flags,
        RenderPrimitiveDirtyFlags flag) noexcept
    {
        return (flags & flag) != RenderPrimitiveDirtyFlags::None;
    }

    struct RenderPrimitive
    {
        RenderPrimitive();
        ~RenderPrimitive();

        RenderPrimitive(const RenderPrimitive&) = delete;
        RenderPrimitive& operator=(const RenderPrimitive&) = delete;
        RenderPrimitive(RenderPrimitive&&) noexcept;
        RenderPrimitive& operator=(RenderPrimitive&&) noexcept;

        bool SetLocalToWorld(const Ant::Math::Matrix4x4& localToWorld) noexcept;
        bool SetStaticMesh(Ant::SharedPtr<const Ant::Asset::StaticMeshAsset> staticMesh) noexcept;
        bool SetMaterial(Ant::SharedPtr<const Ant::Asset::MaterialAsset> material) noexcept;
        [[nodiscard]] const RenderPrimitiveVirtualData* GetVirtualData() const noexcept { return m_Virtual.Get(); }
        [[nodiscard]] const Ant::SharedPtr<const Asset::VirtualAssetIndex>& GetVirtualGeometry() const noexcept;
        [[nodiscard]] const VirtualTextureSources& GetVirtualTextures() const noexcept;
        [[nodiscard]] const VirtualTextureSources& GetSectionVirtualTextures(std::size_t section) const noexcept;
        void AddDirtyFlag(RenderPrimitiveDirtyFlags flag) noexcept;
        void ClearDirtyFlags() noexcept;

        RenderPrimitiveKey m_Key;
        RenderPrimitiveId m_Id;
        Ant::SharedPtr<const Ant::Asset::StaticMeshAsset> m_StaticMesh;
        Ant::SharedPtr<const Ant::Asset::MaterialAsset> m_Material;
        Ant::SharedPtr<const Ant::Asset::TextureAsset> m_AlbedoTexture;
        Ant::SharedPtr<const Ant::Asset::TextureAsset> m_NormalTexture;
        Ant::SharedPtr<const Ant::Asset::TextureAsset> m_OrmTexture;
        Ant::SharedPtr<StaticMeshRenderResource> m_Resource;
        Ant::SharedPtr<MaterialRenderResource> m_MaterialResource;
        std::vector<Ant::SharedPtr<MaterialRenderResource>> m_SectionMaterials;
        Ant::SharedPtr<const Ant::RHI::MeshSkinPalette> m_SkinPalette;
        Ant::Math::Bounds m_PosedLocalBounds;
        std::uint64_t m_SkinPoseRevision = 0;
        Ant::Math::Bounds m_WorldBounds;
        std::uint64_t m_LastMovedSerial = 0;
        bool m_bMotionExpected = false;
        std::uint32_t m_FoliageSpecies = 0;
        std::uint32_t m_FoliageSeed = 0;
        std::uint32_t m_FoliageLayer = 0;
        float m_FoliageDistance = 0;
        Ant::Math::Matrix4x4 m_LocalToWorld = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Matrix4x4 m_NormalToWorld = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Matrix4x4 m_PreviousLocalToWorld = Ant::Math::Matrix4x4::Identity();
        Ant::Math::LinearColor m_MaterialBaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        std::uint64_t m_TransformRevision = 0;
        std::uint64_t m_StaticMeshRevision = 0;
        std::uint64_t m_MaterialRevision = 0;
        std::uint64_t m_LastSeenSyncSerial = 0;
        RenderPrimitiveDirtyFlags m_DirtyFlags = RenderPrimitiveDirtyFlags::None;

    private:
        friend class RenderScene;
        Ant::UniquePtr<RenderPrimitiveVirtualData> m_Virtual;
    };

    class RenderScene final
    {
    public:
        RenderScene();
        ~RenderScene();

        RenderScene(const RenderScene&) = delete;
        RenderScene& operator=(const RenderScene&) = delete;
        RenderScene(RenderScene&&) noexcept;
        RenderScene& operator=(RenderScene&&) noexcept;

        RenderPrimitive& AddPrimitive(const RenderPrimitiveKey& key);
        [[nodiscard]] Ant::UniquePtr<RenderPrimitiveVirtualData> TakeVirtualData(RenderPrimitive& primitive) noexcept;
        void SetVirtualData(RenderPrimitive& primitive, Ant::UniquePtr<RenderPrimitiveVirtualData> data) noexcept;
        [[nodiscard]] std::size_t GetVirtualPayloadBytes() const noexcept { return m_VirtualPayloadBytes; }
        bool RemovePrimitive(const RenderPrimitiveKey& key);
        bool RemovePrimitive(RenderPrimitiveId id);
        RenderPrimitive* FindPrimitive(const RenderPrimitiveKey& key) noexcept;
        const RenderPrimitive* FindPrimitive(const RenderPrimitiveKey& key) const noexcept;
        RenderPrimitive* FindPrimitive(RenderPrimitiveId id) noexcept;
        const RenderPrimitive* FindPrimitive(RenderPrimitiveId id) const noexcept;

        std::uint64_t BeginSync() noexcept;
        void MarkSeen(RenderPrimitive& primitive, std::uint64_t syncSerial) noexcept;
        std::size_t RemoveUnseen(std::uint64_t syncSerial);
        std::size_t RemoveUnseenForActor(Ant::Scene::ActorHandle actor, std::uint64_t syncSerial);
        std::uint64_t GetSyncSerial() const noexcept { return m_SyncSerial; }
        void Reset() noexcept;
        std::size_t GetPrimitiveCount() const noexcept;

        template <typename TVisitor>
        void ForEachPrimitive(TVisitor&& visitor)
        {
            for (PrimitiveSlot& slot : m_Slots)
            {
                if (slot.m_Primitive)
                {
                    visitor(*slot.m_Primitive);
                }
            }
        }

        template <typename TVisitor>
        void ForEachPrimitive(TVisitor&& visitor) const
        {
            for (const PrimitiveSlot& slot : m_Slots)
            {
                if (slot.m_Primitive)
                {
                    visitor(*slot.m_Primitive);
                }
            }
        }

    private:
        struct PrimitiveSlot
        {
            Ant::UniquePtr<RenderPrimitive> m_Primitive;
            std::uint32_t m_Generation = 1;
        };

        static void AdvanceGeneration(std::uint32_t& generation) noexcept;

        std::vector<PrimitiveSlot> m_Slots;
        std::map<RenderPrimitiveKey, RenderPrimitiveId> m_ByKey;
        std::uint64_t m_Epoch;
        std::vector<std::uint32_t> m_FreeSlots;
        std::size_t m_PrimitiveCount = 0;
        std::size_t m_VirtualPayloadBytes = 0;
        std::uint64_t m_SyncSerial = 0;
    };
}
