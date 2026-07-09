#include "AssetId.h"

namespace Ant::Asset
{
    Ant::Result<AssetId, std::string> AssetId::Parse(std::string_view text)
    {
        Ant::Result<Ant::Guid, std::string> guid = Ant::Guid::Parse(text);
        if (!guid.HasValue())
        {
            return Ant::Failure<AssetId, std::string>(guid.GetError());
        }
        return Persistent(guid.GetValue());
    }

    Ant::Result<AssetId, std::string> AssetId::Persistent(Ant::Guid guid)
    {
        if (guid.IsZero())
        {
            return Ant::Failure<AssetId, std::string>("persistent asset id cannot be zero");
        }

        AssetId id;
        id.m_Guid = guid;
        id.m_bPersistent = true;
        return Ant::Success<AssetId, std::string>(id);
    }

    bool AssetId::IsPersistent() const noexcept
    {
        return m_bPersistent && !m_Guid.IsZero();
    }

    std::string AssetId::ToString() const
    {
        return m_Guid.ToString();
    }
}
