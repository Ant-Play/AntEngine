#pragma once

#include "StaticMeshComponent.h"
#include <limits>

namespace Ant::Scene
{
    // A plant may have several disjoint mesh layers. Layer 0 is the enduring silhouette,
    // layer 1 holds secondary sprays and layer 2 carries detail visible at walking distance.
    class FoliageComponent final : public StaticMeshComponent
    {
      public:
        struct Settings
        {
            std::uint64_t m_Species=1;
            std::uint64_t m_Seed=0;
            std::uint64_t m_Layer=0;
            float m_CullDistance=0;
            bool Valid() const noexcept
            {
                return m_Species>0 && m_Species<=65535 && m_Seed<=std::numeric_limits<std::uint32_t>::max() &&
                       m_Layer<=2 && m_CullDistance>=0 && m_CullDistance<=100000;
            }
            bool operator==(const Settings&) const = default;
        };
        const Settings& GetFoliage() const noexcept { return m_Settings; }
        [[nodiscard]] bool SetFoliage(const Settings& next) noexcept { return Apply(next,false); }
      private:
        friend class FoliagePropertyAccess;
        bool Apply(const Settings& value,bool prepared) noexcept
        {
            if (!value.Valid() ||
                (prepared ? !IsPreparedAuthoredPropertyClaimed() : !CanMutateAuthoredProperty())) return false;
            if (m_Settings==value) return true;
            m_Settings=value;
            NotifySerializedAuthoredPropertyChanged();
            return true;
        }
        Settings m_Settings;
    };
}
