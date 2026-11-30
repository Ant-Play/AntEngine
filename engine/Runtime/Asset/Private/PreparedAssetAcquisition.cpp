#include "PreparedAssetAcquisition.h"

#include "AssetPublicationInternals.h"

#include <exception>

namespace Ant::Asset
{
    AssetAcquisitionLedger::AssetAcquisitionLedger() noexcept = default;

    AssetAcquisitionLedger::AssetAcquisitionLedger(Ant::SharedPtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    AssetAcquisitionLedger::AssetAcquisitionLedger(AssetAcquisitionLedger&&) noexcept =
        default;

    AssetAcquisitionLedger& AssetAcquisitionLedger::operator=(
        AssetAcquisitionLedger&& other) noexcept
    {
        if (this != &other)
        {
            if (m_State != nullptr && !m_State->m_bRetired &&
                m_State->m_Kind != AssetAcquisitionLedgerKind::Empty)
            {
                std::terminate();
            }
            m_State = std::move(other.m_State);
        }
        return *this;
    }

    AssetAcquisitionLedger::~AssetAcquisitionLedger() noexcept
    {
        if (m_State != nullptr && !m_State->m_bRetired &&
            m_State->m_Kind != AssetAcquisitionLedgerKind::Empty)
        {
            std::terminate();
        }
    }

    bool AssetAcquisitionLedger::IsEmpty() const noexcept
    {
        return m_State == nullptr || m_State->m_Kind == AssetAcquisitionLedgerKind::Empty;
    }

    AssetAcquisitionLedgerKind AssetAcquisitionLedger::GetKind() const noexcept
    {
        return m_State != nullptr ? m_State->m_Kind : AssetAcquisitionLedgerKind::Empty;
    }

    const AssetAcquisitionRecord* AssetAcquisitionLedger::GetScene() const noexcept
    {
        return m_State != nullptr && m_State->m_Scene.has_value()
            ? &*m_State->m_Scene
            : nullptr;
    }

    std::span<const AssetAcquisitionRecord>
    AssetAcquisitionLedger::GetDependencies() const noexcept
    {
        return m_State != nullptr
            ? std::span<const AssetAcquisitionRecord>(m_State->m_Dependencies)
            : std::span<const AssetAcquisitionRecord>{};
    }

    PreparedAssetAcquisitionPublication::PreparedAssetAcquisitionPublication(
        Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    PreparedAssetAcquisitionPublication::PreparedAssetAcquisitionPublication(
        PreparedAssetAcquisitionPublication&&) noexcept = default;

    PreparedAssetAcquisitionPublication&
    PreparedAssetAcquisitionPublication::operator=(
        PreparedAssetAcquisitionPublication&& other) noexcept
    {
        if (this != &other)
        {
            Abort();
            m_State = std::move(other.m_State);
        }
        return *this;
    }

    PreparedAssetAcquisitionPublication::~PreparedAssetAcquisitionPublication() noexcept
    {
        Abort();
    }

    bool PreparedAssetAcquisitionPublication::IsPrepared() const noexcept
    {
        return m_State != nullptr &&
            m_State->m_Phase == PreparedAcquisitionPhase::Prepared;
    }

    AssetAcquisitionLedgerKind
    PreparedAssetAcquisitionPublication::GetPreparedLedgerKind() const noexcept
    {
        return IsPrepared() && m_State->m_PreparedLedger != nullptr
            ? m_State->m_PreparedLedger->m_Kind
            : AssetAcquisitionLedgerKind::Empty;
    }

    const AssetAcquisitionRecord*
    PreparedAssetAcquisitionPublication::GetPreparedScene() const noexcept
    {
        return IsPrepared() && m_State->m_PreparedLedger != nullptr &&
                m_State->m_PreparedLedger->m_Scene.has_value()
            ? &*m_State->m_PreparedLedger->m_Scene
            : nullptr;
    }

    std::span<const AssetAcquisitionRecord>
    PreparedAssetAcquisitionPublication::GetPreparedDependencies() const noexcept
    {
        return IsPrepared() && m_State->m_PreparedLedger != nullptr
            ? std::span<const AssetAcquisitionRecord>(
                  m_State->m_PreparedLedger->m_Dependencies)
            : std::span<const AssetAcquisitionRecord>{};
    }

    std::span<const std::byte>
    PreparedAssetAcquisitionPublication::GetOwnedAuthoritativeSceneContent() const noexcept
    {
        return IsPrepared()
            ? std::span<const std::byte>(m_State->m_AuthoritativeContent)
            : std::span<const std::byte>{};
    }

    std::array<std::byte, 32>
    PreparedAssetAcquisitionPublication::GetAuthoritativeSceneContentDigest() const noexcept
    {
        return IsPrepared() ? m_State->m_ContentDigest : std::array<std::byte, 32>{};
    }

    void PreparedAssetAcquisitionPublication::Abort() noexcept
    {
        if (m_State == nullptr)
        {
            return;
        }
        AssetManager* manager = m_State->m_Manager;
        const bool previousMutationState =
            manager != nullptr ? manager->m_bOwnershipMutationActive : false;
        if (manager != nullptr)
        {
            manager->m_bOwnershipMutationActive = true;
        }
        m_State.Reset();
        if (manager != nullptr)
        {
            manager->m_bOwnershipMutationActive = previousMutationState;
        }
    }
}
