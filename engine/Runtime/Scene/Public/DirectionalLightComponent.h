#pragma once

#include "SceneComponent.h"

#include "Math/Color.h"
#include "Math/Vector.h"

#include <cstdint>

namespace Ant::Scene
{
    class DirectionalLightComponent : public SceneComponent
    {
    public:
        const Ant::Math::LinearColor& GetLightColor() const noexcept;
        void SetLightColor(const Ant::Math::LinearColor& color) noexcept;

        float GetIntensity() const noexcept;
        void SetIntensity(float intensity);

        bool IsLightEnabled() const noexcept;
        void SetLightEnabled(bool bEnabled) noexcept;

        Ant::Math::Vector3 GetDirection() const noexcept;
        std::uint64_t GetLightRevision() const noexcept;

    private:
        void AdvanceLightRevision() noexcept;

        Ant::Math::LinearColor m_LightColor = Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f);
        float m_Intensity = 1.0f;
        std::uint64_t m_LightRevision = 0;
        bool m_bEnabled = true;
    };
}
