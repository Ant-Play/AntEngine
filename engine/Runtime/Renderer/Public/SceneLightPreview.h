#pragma once

#include "RenderScene.h"

namespace Ant::Render
{
    struct SceneLightValues
    {
        Ant::Math::LinearColor m_Color;
        float m_Intensity = 0;
        float m_Range = 0;
        friend bool operator==(const SceneLightValues& a,const SceneLightValues& b) noexcept
        {
            return a.m_Color.IsNearlyEqual(b.m_Color,0.f) && a.m_Intensity==b.m_Intensity && a.m_Range==b.m_Range;
        }
    };

    // An immutable per-view layer. Captured by the renderer until the next
    // frame, never installed on world components or their persistent proxies.
    struct SceneLightPreview final
    {
        std::map<RenderPrimitiveKey,SceneLightValues> m_Values;

        const SceneLightValues* Find(const RenderPrimitiveKey& key) const noexcept
        {
            const auto it=m_Values.find(key);
            return it==m_Values.end()?nullptr:&it->second;
        }
    };
}
