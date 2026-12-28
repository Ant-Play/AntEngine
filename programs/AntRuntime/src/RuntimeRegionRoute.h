#pragma once

#include "AssetImporter.h"
#include "Actor.h"
#include "GameInstance.h"
#include "Identifiers/SceneObjectId.h"
#include "IO/NativeIoPath.h"
#include "Math/Transform.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <optional>
#include <numbers>
#include <span>
#include <stdexcept>

namespace Ant::Game
{
    struct RouteSubject
    {
        Scene::SceneObjectId m_Actor;
        Math::Vector3 m_EyeOffset, m_FocusOffset;
    };

    struct RegionRouteKey final
    {
        std::uint32_t m_Frame;
        Ant::Math::Vector3 m_Position;
        std::optional<Ant::Math::Quaternion> m_Rotation;
        std::optional<RouteSubject> m_Subject;
        std::optional<double> m_FieldOfView;
        bool m_bSubjectResolved = false;
    };

    inline std::vector<RegionRouteKey> ReadRegionRoute(const std::filesystem::path& path)
    {
        using Json::ValueType;
        auto bytes = Asset::ReadAssetSourceFile(Core::ToNativeIoPath(path));
        if (!bytes) throw std::runtime_error(bytes.GetError());
        auto parsed = Json::Parse(bytes.GetValue(), path.string());
        if (!parsed || parsed.GetValue().GetType() != ValueType::Object)
            throw std::runtime_error("invalid region route document");
        const auto& object = parsed.GetValue().GetObject();
        const auto version = object.at("Version").ReadInt();
        const auto& keys = object.at("Keys");
        if (!version || version.GetValue() != 1 || keys.GetType() != ValueType::Array || object.size() != 2)
            throw std::runtime_error("unsupported region route document");

        const auto number = [](const Json::Value& value) {
            double result;
            switch (value.GetType())
            {
            case ValueType::Number: result = value.GetNumber(); break;
            case ValueType::Integer: result = static_cast<double>(value.GetInteger()); break;
            case ValueType::UnsignedInteger: result = static_cast<double>(value.GetUnsignedInteger()); break;
            default: throw std::runtime_error("region route coordinates must be numeric");
            }
            if (!std::isfinite(result) || std::abs(result) > 1e9)
                throw std::runtime_error("region route coordinate exceeds world limits");
            return result;
        };
        std::vector<RegionRouteKey> result;
        for (const auto& value : keys.GetArray())
        {
            if (value.GetType() != ValueType::Object) throw std::runtime_error("invalid region route key");
            const auto& key = value.GetObject();
            const auto frame = key.at("Frame").ReadInt();
            const auto& position = key.at("Position");
            const auto rotation = key.find("Rotation");
            const auto subject = key.find("Subject");
            const auto fov = key.find("FovY");
            if (!frame || frame.GetValue() < 1 || position.GetType() != ValueType::Array ||
                position.GetArray().size() != 3 || key.size() !=
                2u + (rotation != key.end()) + (subject != key.end()) + (fov != key.end()))
                throw std::runtime_error("invalid region route frame or position");
            const auto& coords = position.GetArray();
            RegionRouteKey item{static_cast<std::uint32_t>(frame.GetValue()),
                {number(coords[0]), number(coords[1]), number(coords[2])}, {}};
            if (fov != key.end())
            {
                const auto degrees = number(fov->second);
                if (degrees < 5 || degrees > 160) throw std::runtime_error("region route FovY must be 5..160 degrees");
                item.m_FieldOfView = degrees;
            }
            if (subject != key.end())
            {
                if (subject->second.GetType() != ValueType::Object) throw std::runtime_error("invalid route Subject");
                const auto& shot = subject->second.GetObject();
                if (shot.size() != 3 || shot.at("Actor").GetType() != ValueType::String)
                    throw std::runtime_error("route Subject needs Actor, EyeOffset and FocusOffset");
                const auto id = Scene::SceneObjectId::Parse(shot.at("Actor").GetString());
                if (!id) throw std::runtime_error("invalid route Subject.Actor ID");
                const auto triple = [&](const char* name) {
                    const auto& vector = shot.at(name);
                    if (vector.GetType() != ValueType::Array || vector.GetArray().size() != 3)
                        throw std::runtime_error(std::string("invalid route Subject.") + name);
                    const auto& values = vector.GetArray();
                    return Math::Vector3(number(values[0]), number(values[1]), number(values[2]));
                };
                item.m_Subject = RouteSubject{id.GetValue(), triple("EyeOffset"), triple("FocusOffset")};
                if ((item.m_Subject->m_FocusOffset - item.m_Subject->m_EyeOffset).IsNearlyZero())
                    throw std::runtime_error("route Subject eye and focus coincide");
            }
            if (rotation != key.end())
            {
                if (rotation->second.GetType() != ValueType::Array || rotation->second.GetArray().size() != 4)
                    throw std::runtime_error("region route rotation requires an xyzw quaternion");
                const auto& q = rotation->second.GetArray();
                const Math::Quaternion orientation(number(q[0]), number(q[1]), number(q[2]), number(q[3]));
                if (orientation.SizeSquared() < 1e-12) throw std::runtime_error("degenerate region route quaternion");
                item.m_Rotation = orientation.Normalized();
            }
            if (!result.empty() && item.m_Frame <= result.back().m_Frame)
                throw std::runtime_error("region route frames must be strictly ascending");
            result.push_back(item);
        }
        if (result.empty() || result.front().m_Frame != 1)
            throw std::runtime_error("region route must start at frame 1");
        return result;
    }

    inline RegionRouteKey SampleRegionRoute(std::span<const RegionRouteKey> keys, std::uint32_t frame)
    {
        const auto right = std::ranges::upper_bound(keys, frame, {}, &RegionRouteKey::m_Frame);
        if (right == keys.begin()) return keys.front();
        const auto& left = *(right - 1);
        if (right == keys.end()) return left;
        const double alpha = static_cast<double>(frame - left.m_Frame) / (right->m_Frame - left.m_Frame);
        RegionRouteKey view = left;
        view.m_Frame = frame;
        view.m_Position = left.m_Position + (right->m_Position - left.m_Position) * alpha;
        if (left.m_Rotation && right->m_Rotation)
            view.m_Rotation = Math::Quaternion::Slerp(*left.m_Rotation, *right->m_Rotation, alpha);
        return view;
    }

    inline void FocusRouteSubject(const GameInstance& game, RegionRouteKey& view)
    {
        if (!view.m_Subject) return;
        const auto& subject = *view.m_Subject;
        const auto owner = game.GetWorld().GetSceneObjectRegistry().ResolveActor(subject.m_Actor);
        if (!owner.IsResolved()) return;
        const auto transform = owner.m_Actor->GetActorTransform();
        const auto eye = transform.TransformPoint(subject.m_EyeOffset);
        const auto direction = transform.TransformPoint(subject.m_FocusOffset) - eye;
        if (direction.IsNearlyZero()) return;
        const double yaw = std::atan2(direction.Y(), direction.X()) * 180 / std::numbers::pi;
        const double pitch = std::atan2(direction.Z(), std::hypot(direction.X(), direction.Y())) * 180 / std::numbers::pi;
        view.m_Position = eye;
        view.m_Rotation = Math::Quaternion(.5, .5, .5, .5) *
            Math::Quaternion::FromAxisAngleDegrees(Math::Vector3::RightVector(), -pitch) *
            Math::Quaternion::FromAxisAngleDegrees(Math::Vector3::UpVector(), yaw);
        view.m_bSubjectResolved = true;
    }
}
