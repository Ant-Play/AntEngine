#pragma once

#include "Identifiers/SceneObjectId.h"
#include "Math/Transform.h"
#include "Misc/Guid.h"
#include "Misc/Result.h"

#include <array>
#include <cstdint>
#include <string>

namespace Ant::Editor
{
    class EditorContext;

    // Only the viewport uses the draft. The level, current camera, play
    // world and autosave image continue to see the authored values.
    class EditorCameraPilot final
    {
    public:
        enum class Guide { None, Thirds, Golden, Crosshair, Diagonal, Grid };
        struct Format {const char* name;double ratio;};
        static constexpr std::array<Format,6> Formats{{
            {"Camera",0.},{"16:9",16./9.},{"2.39:1",2.39},{"4:3",4./3.},{"1:1",1.},{"9:16",9./16.}
        }};
        static constexpr std::array<const char*,6> Guides{
            "None","Thirds","Golden ratio","Crosshair","Diagonals","Grid"
        };

        [[nodiscard]] static Ant::Result<EditorCameraPilot,std::string> FromSelection(const EditorContext&);
        [[nodiscard]] bool Current(const EditorContext&) const;
        [[nodiscard]] bool Changed() const noexcept;
        [[nodiscard]] double Aspect() const noexcept;
        [[nodiscard]] Ant::Status Apply(EditorContext&) const;
        void Reset() noexcept;
        [[nodiscard]] const std::string& Name() const noexcept {return m_Name;}
        [[nodiscard]] double NearClip() const noexcept {return m_Near;}
        [[nodiscard]] double FarClip() const noexcept {return m_Far;}
        [[nodiscard]] double Travel() const noexcept;

        Ant::Math::Transform pose;
        double fov=60.;
        unsigned format=0;
        Guide guide=Guide::Thirds;
        bool safe=true, centre=false;
    private:
        std::string m_Name;
        Ant::Guid m_Scene;
        Ant::Scene::SceneObjectId m_Actor,m_Component;
        std::uint64_t m_WorldRevision=0;
        Ant::Math::Transform m_Source,m_Root;
        double m_Fov=60.,m_Aspect=16./9.,m_Near=.1,m_Far=1000.;
    };
}
