#include "RenderScene.h"

#include "MaterialRenderResource.h"
#include "StaticMeshRenderResource.h"

#include <utility>
#include <algorithm>
#include <atomic>
#include <limits>
#include <stdexcept>

namespace Ant::Render
{
    namespace
    {
        std::uint64_t NewSceneEpoch() noexcept
        {
            static std::atomic<std::uint64_t> next{1};
            const auto value=next.fetch_add(1, std::memory_order_relaxed);
            if (!value) std::terminate();
            return value;
        }
    }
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
        Ant::SharedPtr<const Ant::Asset::StaticMeshAsset> staticMesh) noexcept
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
        Ant::SharedPtr<const Ant::Asset::MaterialAsset> material) noexcept
    {
        if (m_Material == material)
        {
            return false;
        }

        m_Material = std::move(material);
        AddDirtyFlag(RenderPrimitiveDirtyFlags::Material);
        return true;
    }

    const Ant::SharedPtr<const Asset::VirtualAssetIndex>& RenderPrimitive::GetVirtualGeometry() const noexcept
    {
        static const Ant::SharedPtr<const Asset::VirtualAssetIndex> empty;
        return m_Virtual ? m_Virtual->m_Geometry : empty;
    }

    const VirtualTextureSources& RenderPrimitive::GetVirtualTextures() const noexcept
    {
        static const VirtualTextureSources empty{};
        return m_Virtual ? m_Virtual->m_Textures : empty;
    }

    const VirtualTextureSources& RenderPrimitive::GetSectionVirtualTextures(std::size_t section) const noexcept
    {
        if (m_Virtual)
        {
            const auto& sections = m_Virtual->m_SectionTextures;
            const auto found = std::ranges::lower_bound(sections, section, {},
                &RenderPrimitiveVirtualData::SectionTextures::m_Section);
            if (found != sections.end() && found->m_Section == section)
                return found->m_Textures;
        }
        return GetVirtualTextures();
    }

    void RenderPrimitive::AddDirtyFlag(RenderPrimitiveDirtyFlags flag) noexcept
    {
        m_DirtyFlags = m_DirtyFlags | flag;
    }

    void RenderPrimitive::ClearDirtyFlags() noexcept
    {
        m_DirtyFlags = RenderPrimitiveDirtyFlags::None;
    }

    RenderScene::RenderScene() : m_Epoch(NewSceneEpoch()) {}

    RenderScene::~RenderScene() = default;

    RenderScene::RenderScene(RenderScene&& other) noexcept : RenderScene()
    {
        *this = std::move(other);
    }

    RenderScene& RenderScene::operator=(RenderScene&& other) noexcept
    {
        if (this != &other)
        {
            m_Slots=std::move(other.m_Slots);
            m_ByKey=std::move(other.m_ByKey);
            m_FreeSlots=std::move(other.m_FreeSlots);
            m_Epoch=std::exchange(other.m_Epoch,NewSceneEpoch());
            m_PrimitiveCount=std::exchange(other.m_PrimitiveCount,0);
            m_VirtualPayloadBytes = std::exchange(other.m_VirtualPayloadBytes, 0);
            m_SyncSerial=std::exchange(other.m_SyncSerial,0);
        }
        return *this;
    }

    RenderPrimitive& RenderScene::AddPrimitive(const RenderPrimitiveKey& key)
    {
        if (RenderPrimitive* existing = FindPrimitive(key))
        {
            return *existing;
        }

        auto primitive = Ant::MakeUnique<RenderPrimitive>();
        const bool recycle = !m_FreeSlots.empty();
        const auto index = recycle ? m_FreeSlots.back() : static_cast<std::uint32_t>(m_Slots.size());
        if (!recycle)
        {
            if (m_Slots.size() == std::numeric_limits<std::uint32_t>::max()) throw std::length_error("renderer primitive capacity");
            if (m_Slots.size() == m_Slots.capacity())
            {
                const auto capacity = std::max<std::size_t>(16, m_Slots.size() * 2);
                m_FreeSlots.reserve(capacity);
                m_Slots.reserve(capacity);
            }
        }
        const auto generation = recycle ? m_Slots[index].m_Generation : 1u;
        primitive->m_Key = key;
        primitive->m_Id = {index, generation, m_Epoch};
        m_ByKey.emplace(key, primitive->m_Id);
        if (recycle) m_FreeSlots.pop_back();
        else m_Slots.emplace_back();
        auto& slot = m_Slots[index];
        primitive->AddDirtyFlag(RenderPrimitiveDirtyFlags::Added);

        slot.m_Primitive = std::move(primitive);
        ++m_PrimitiveCount;
        return *slot.m_Primitive;
    }

    Ant::UniquePtr<RenderPrimitiveVirtualData> RenderScene::TakeVirtualData(RenderPrimitive& primitive) noexcept
    {
        if (primitive.m_Virtual)
            m_VirtualPayloadBytes -= primitive.m_Virtual->GetPayloadBytes();
        return std::move(primitive.m_Virtual);
    }

    void RenderScene::SetVirtualData(
        RenderPrimitive& primitive, Ant::UniquePtr<RenderPrimitiveVirtualData> data) noexcept
    {
        if (primitive.m_Virtual)
            m_VirtualPayloadBytes -= primitive.m_Virtual->GetPayloadBytes();
        if (data)
            m_VirtualPayloadBytes += data->GetPayloadBytes();
        primitive.m_Virtual = std::move(data);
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
        if (!id.IsValid() || id.m_Epoch != m_Epoch || id.m_Index >= m_Slots.size())
        {
            return false;
        }

        PrimitiveSlot& slot = m_Slots[id.m_Index];
        if (slot.m_Generation != id.m_Generation || !slot.m_Primitive)
        {
            return false;
        }

        m_ByKey.erase(slot.m_Primitive->m_Key);
        if (const auto* virtualData = slot.m_Primitive->GetVirtualData())
            m_VirtualPayloadBytes -= virtualData->GetPayloadBytes();
        slot.m_Primitive.reset();
        AdvanceGeneration(slot.m_Generation);
        m_FreeSlots.push_back(id.m_Index);
        --m_PrimitiveCount;
        return true;
    }

    RenderPrimitive* RenderScene::FindPrimitive(const RenderPrimitiveKey& key) noexcept
    {
        const auto found = m_ByKey.find(key);
        return found == m_ByKey.end() ? nullptr : FindPrimitive(found->second);
    }

    const RenderPrimitive* RenderScene::FindPrimitive(const RenderPrimitiveKey& key) const noexcept
    {
        const auto found = m_ByKey.find(key);
        return found == m_ByKey.end() ? nullptr : FindPrimitive(found->second);
    }

    std::size_t RenderScene::RemoveUnseenForActor(Ant::Scene::ActorHandle actor, std::uint64_t serial)
    {
        std::size_t removed = 0;
        auto it = m_ByKey.lower_bound({ actor, Ant::Scene::ComponentHandle(0, 0) });
        while (it != m_ByKey.end() && it->first.m_Actor == actor)
        {
            const auto id = (it++)->second;
            if (auto* entry = FindPrimitive(id); entry && entry->m_LastSeenSyncSerial != serial)
            {
                RemovePrimitive(id);
                ++removed;
            }
        }
        return removed;
    }

    RenderPrimitive* RenderScene::FindPrimitive(RenderPrimitiveId id) noexcept
    {
        if (!id.IsValid() || id.m_Epoch != m_Epoch || id.m_Index >= m_Slots.size())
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
        if (!id.IsValid() || id.m_Epoch != m_Epoch || id.m_Index >= m_Slots.size())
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

            RemovePrimitive(slot.m_Primitive->m_Id);
            ++removedCount;
        }

        return removedCount;
    }

    void RenderScene::Reset() noexcept
    {
        m_Slots.clear();
        m_ByKey.clear();
        m_Epoch=NewSceneEpoch();
        m_FreeSlots.clear();
        m_PrimitiveCount = 0;
        m_VirtualPayloadBytes = 0;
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
