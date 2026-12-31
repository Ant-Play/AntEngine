#pragma once

#include "Identifiers/SceneObjectId.h"
#include "Math/Transform.h"
#include "RenderCamera.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Render
{
    enum class SequenceInterpolation { Smooth, Linear, Hold };

    struct SequenceKey
    {
        int m_Frame=0;
        Math::Transform m_Pose=Math::Transform::Identity();
        SequenceInterpolation m_Blend=SequenceInterpolation::Smooth;
        double m_Fov=60;
        double m_Near=.05;
        double m_Far=1000;
    };

    struct SequenceTrack
    {
        // The camera is a view, independent of the scene's active gameplay camera.
        Scene::SceneObjectId m_Actor;
        std::string m_Name;
        bool m_Muted=false;
        std::vector<SequenceKey> m_Keys;

        [[nodiscard]] bool IsCamera() const noexcept {return !m_Actor.IsValid();}
        [[nodiscard]] std::optional<SequenceKey> Sample(double frame) const noexcept;
        void SetKey(const SequenceKey& key);
        [[nodiscard]] bool MoveKey(int from,int to,bool copy);
    };

    struct SequenceMarker
    {
        int m_Frame=0;
        std::string m_Name;
    };

    struct LevelSequence
    {
        static constexpr std::size_t MaxFileBytes=8*1024*1024;
        Guid m_Scene;
        int m_Rate=30;
        int m_LastFrame=150;
        std::vector<SequenceTrack> m_Tracks;
        std::vector<SequenceMarker> m_Markers;

        [[nodiscard]] double PlaybackFrame(double seconds,bool loop) const noexcept;
        [[nodiscard]] bool HasKeys() const noexcept;
        [[nodiscard]] std::string Serialize() const;
        [[nodiscard]] static LevelSequence Parse(std::string_view bytes,Guid expectedScene);
    };

    [[nodiscard]] std::string SequenceFile(Guid scene,bool packaged=false);
    [[nodiscard]] RenderCamera SequenceCamera(const SequenceKey& key,float width,float height);
}
