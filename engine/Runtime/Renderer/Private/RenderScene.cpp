#include "RenderScene.h"

#include "MaterialRenderResource.h"
#include "StaticMeshRenderResource.h"

#include <utility>

namespace Ant::Render
{
    RenderPrimitive::RenderPrimitive() = default;

    RenderPrimitive::~RenderPrimitive() = default;

    RenderPrimitive::RenderPrimitive(RenderPrimitive&&) noexcept = default;

    RenderPrimitive& RenderPrimitive::operator=(RenderPrimitive&&) noexcept = default;

    bool RenderPrimitive::SetLocalToWorld(const Ant::Math::Matrix4x4& localToWorld) noexcept
    {
        if (m_LocalToWorld.IsNearlyEqual(localToWorld))
        {
            m_PreviousLocalToWorld = m_LocalToWorld;
            return false;
        }

        m_PreviousLocalToWorld = m_LocalToWorld;
        m_LocalToWorld = localToWorld;
        AddDirtyFlag(RenderPrimitiveDirtyFlags::Transform);
        return true;
    }

    bool RenderPrimitive::SetStaticMesh(
        std::shared_ptr<const Ant::Asset::StaticMeshAsset> staticMesh) noexcept
    {
        if (m_StaticMesh == staticMesh)
        {
            return false;
        }

        m_StaticMesh = std::move(staticMesh);
        AddDirtyFlag(RenderPrimitiveDirtyFlags::Resource);
        return true;
    }

    bool RenderPrimitive::SetMaterial(
        std::shared_ptr<const Ant::Asset::MaterialAsset> material) noexcept
    {
        if (m_Material == material)
        {
            return false;
        }

        m_Material = std::move(material);
        AddDirtyFlag(RenderPrimitiveDirtyFlags::Material);
        return true;
    }

    void RenderPrimitive::AddDirtyFlag(RenderPrimitiveDirtyFlags flag) noexcept
    {
        m_DirtyFlags = m_DirtyFlags | flag;
    }

    void RenderPrimitive::ClearDirtyFlags() noexcept
    {
        m_DirtyFlags = RenderPrimitiveDirtyFlags::None;
    }

    RenderScene::RenderScene() = default;

    RenderScene::~RenderScene() = default;

    RenderScene::RenderScene(RenderScene&&) noexcept = default;

    RenderScene& RenderScene::operator=(RenderScene&&) noexcept = default;

    RenderPrimitive& RenderScene::AddPrimitive(const RenderPrimitiveKey& key)
    {
        if (RenderPrimitive* existing = FindPrimitive(key))
        {
            return *existing;
        }

        std::uint32_t slotIndex = 0;
        if (!m_FreeSlots.empty())
        {
            slotIndex = m_FreeSlots.back();
            m_FreeSlots.pop_back();
        }
        else
        {
            slotIndex = static_cast<std::uint32_t>(m_Slots.size());
            m_Slots.emplace_back();
        }

        PrimitiveSlot& slot = m_Slots[slotIndex];
        auto primitive = std::make_unique<RenderPrimitive>();
        primitive->m_Key = key;
        primitive->m_Id = RenderPrimitiveId{
            .m_Index = slotIndex,
            .m_Generation = slot.m_Generation,
        };
        primitive->AddDirtyFlag(RenderPrimitiveDirtyFlags::Added);

        slot.m_Primitive = std::move(primitive);
        ++m_PrimitiveCount;
        return *slot.m_Primitive;
    }

    bool RenderScene::RemovePrimitive(const RenderPrimitiveKey& key)
    {
        if (RenderPrimitive* primitive = FindPrimitive(key))
        {
            return RemovePrimitive(primitive->m_Id);
        }

        return false;
    }

    bool RenderScene::RemovePrimitive(RenderPrimitiveId id)
    {
        if (!id.IsValid() || id.m_Index >= m_Slots.size())
        {
            return false;
        }

        PrimitiveSlot& slot = m_Slots[id.m_Index];
        if (slot.m_Generation != id.m_Generation || !slot.m_Primitive)
        {
            return false;
        }

        slot.m_Primitive.reset();
        AdvanceGeneration(slot.m_Generation);
        m_FreeSlots.push_back(id.m_Index);
        --m_PrimitiveCount;
        return true;
    }

    RenderPrimitive* RenderScene::FindPrimitive(const RenderPrimitiveKey& key) noexcept
    {
        for (PrimitiveSlot& slot : m_Slots)
        {
            if (slot.m_Primitive && slot.m_Primitive->m_Key == key)
            {
                return slot.m_Primitive.get();
            }
        }

        return nullptr;
    }

    const RenderPrimitive* RenderScene::FindPrimitive(const RenderPrimitiveKey& key) const noexcept
    {
        for (const PrimitiveSlot& slot : m_Slots)
        {
            if (slot.m_Primitive && slot.m_Primitive->m_Key == key)
            {
                return slot.m_Primitive.get();
            }
        }

        return nullptr;
    }

    RenderPrimitive* RenderScene::FindPrimitive(RenderPrimitiveId id) noexcept
    {
        if (!id.IsValid() || id.m_Index >= m_Slots.size())
        {
            return nullptr;
        }

        PrimitiveSlot& slot = m_Slots[id.m_Index];
        if (slot.m_Generation != id.m_Generation)
        {
            return nullptr;
        }

        return slot.m_Primitive.get();
    }

    const RenderPrimitive* RenderScene::FindPrimitive(RenderPrimitiveId id) const noexcept
    {
        if (!id.IsValid() || id.m_Index >= m_Slots.size())
        {
            return nullptr;
        }

        const PrimitiveSlot& slot = m_Slots[id.m_Index];
        if (slot.m_Generation != id.m_Generation)
        {
            return nullptr;
        }

        return slot.m_Primitive.get();
    }

    std::uint64_t RenderScene::BeginSync() noexcept
    {
        ++m_SyncSerial;
        if (m_SyncSerial == 0)
        {
            m_SyncSerial = 1;
        }

        return m_SyncSerial;
    }

    void RenderScene::MarkSeen(RenderPrimitive& primitive, std::uint64_t syncSerial) noexcept
    {
        primitive.m_LastSeenSyncSerial = syncSerial;
    }

    std::size_t RenderScene::RemoveUnseen(std::uint64_t syncSerial)
    {
        std::size_t removedCount = 0;
        for (std::uint32_t slotIndex = 0; slotIndex < m_Slots.size(); ++slotIndex)
        {
            PrimitiveSlot& slot = m_Slots[slotIndex];
            if (!slot.m_Primitive || slot.m_Primitive->m_LastSeenSyncSerial == syncSerial)
            {
                continue;
            }

            slot.m_Primitive.reset();
            AdvanceGeneration(slot.m_Generation);
            m_FreeSlots.push_back(slotIndex);
            --m_PrimitiveCount;
            ++removedCount;
        }

        return removedCount;
    }

    void RenderScene::Reset() noexcept
    {
        m_Slots.clear();
        m_FreeSlots.clear();
        m_PrimitiveCount = 0;
        m_SyncSerial = 0;
    }

    std::size_t RenderScene::GetPrimitiveCount() const noexcept
    {
        return m_PrimitiveCount;
    }

    void RenderScene::AdvanceGeneration(std::uint32_t& generation) noexcept
    {
        ++generation;
        if (generation == 0)
        {
            generation = 1;
        }
    }
}
