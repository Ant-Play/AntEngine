#pragma once

#if defined(_WIN32)
#include "PropertyValue.h"
#include <imgui.h>

#include <string>

namespace Ant::Editor
{
    inline void InputString(const char* label, std::string& text)
    {
        ImGui::InputText(label, text.data(), text.capacity() + 1, ImGuiInputTextFlags_CallbackResize,
            [](ImGuiInputTextCallbackData* data)
            {
                auto& string = *static_cast<std::string*>(data->UserData);
                string.resize(static_cast<std::size_t>(data->BufTextLen));
                data->Buf = string.data();
                return 0;
            }, &text);
    }

    inline bool InputVector3(const char* label, Ant::Math::Vector3& value)
    {
        double xyz[]{value.X(), value.Y(), value.Z()};
        if (!ImGui::InputScalarN(label, ImGuiDataType_Double, xyz, 3, nullptr, nullptr, "%.9g"))
            return false;
        value = Ant::Math::Vector3(xyz[0], xyz[1], xyz[2]);
        return true;
    }

    inline std::string PropertyText(const Ant::Reflection::PropertyValue& value)
    {
        using Type = Ant::Reflection::PropertyValueType;
        switch (value.GetType())
        {
        case Type::String: return value.AsString();
        case Type::AssetReference: return value.AsAssetReference().m_Path;
        case Type::SceneObjectReference:
            return value.AsSceneObjectReference().m_Id.IsValid() ? value.AsSceneObjectReference().m_Id.ToString() : "";
        default: return {};
        }
    }

    inline bool DrawPropertyFields(Ant::Reflection::PropertyValue& value, std::string& text)
    {
        using Value = Ant::Reflection::PropertyValue;
        using Type = Ant::Reflection::PropertyValueType;
        switch (value.GetType())
        {
        case Type::Bool:
        {
            bool v = value.AsBool();
            if (ImGui::Checkbox("Value", &v)) value = Value::FromBool(v);
            break;
        }
        case Type::Int64:
        {
            auto v = value.AsInt64();
            if (ImGui::InputScalar("Value", ImGuiDataType_S64, &v)) value = Value::FromInt64(v);
            break;
        }
        case Type::UInt64:
        {
            auto v = value.AsUInt64();
            if (ImGui::InputScalar("Value", ImGuiDataType_U64, &v)) value = Value::FromUInt64(v);
            break;
        }
        case Type::Float:
        {
            float v = value.AsFloat();
            if (ImGui::InputFloat("Value", &v)) value = Value::FromFloat(v);
            break;
        }
        case Type::Double:
        {
            double v = value.AsDouble();
            if (ImGui::InputDouble("Value", &v, 0, 0, "%.12g")) value = Value::FromDouble(v);
            break;
        }
        case Type::String:
            InputString("Text", text);
            value = Value::FromString(text);
            break;
        case Type::AssetReference:
            InputString("Asset reference", text);
            value = Value::FromAssetReference(text);
            break;
        case Type::SceneObjectReference:
        {
            InputString("Object ID", text);
            Ant::Scene::SceneObjectId id;
            if (!text.empty() && !Ant::Scene::SceneObjectId::TryParse(text, id))
            {
                ImGui::TextDisabled("Enter an object GUID or clear the field.");
                return false;
            }
            value = Value::FromSceneObjectReference(id);
            break;
        }
        case Type::Vector2:
        {
            double xy[]{value.AsVector2().X(), value.AsVector2().Y()};
            if (ImGui::InputScalarN("X / Y", ImGuiDataType_Double, xy, 2))
                value = Value::FromVector2(Ant::Math::Vector2(xy[0], xy[1]));
            break;
        }
        case Type::Vector3:
        {
            auto v = value.AsVector3();
            if (InputVector3("X / Y / Z", v)) value = Value::FromVector3(v);
            break;
        }
        case Type::Quaternion:
        {
            const auto& q = value.AsQuaternion();
            double xyzw[]{q.X(), q.Y(), q.Z(), q.W()};
            if (ImGui::InputScalarN("X / Y / Z / W", ImGuiDataType_Double, xyzw, 4))
                value = Value::FromQuaternion(Ant::Math::Quaternion(xyzw[0], xyzw[1], xyzw[2], xyzw[3]));
            break;
        }
        case Type::LinearColor:
        {
            const auto& c = value.AsLinearColor();
            float rgba[]{c.R(), c.G(), c.B(), c.A()};
            if (ImGui::ColorEdit4("Linear RGBA", rgba, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR))
                value = Value::FromLinearColor(Ant::Math::LinearColor(rgba[0], rgba[1], rgba[2], rgba[3]));
            break;
        }
        case Type::Transform:
        {
            auto transform = value.AsTransform();
            auto position = transform.GetLocation();
            auto scale = transform.GetScale();
            const auto rotation = transform.GetRotation().ToRotator();
            double angles[]{rotation.Pitch(), rotation.Yaw(), rotation.Roll()};
            if (InputVector3("Location", position)) transform.SetLocation(position);
            if (ImGui::InputScalarN("Pitch / Yaw / Roll (deg)", ImGuiDataType_Double, angles, 3, nullptr, nullptr, "%.8g"))
                transform.SetRotation(Ant::Math::Rotator(angles[0], angles[1], angles[2]).Quaternion());
            if (InputVector3("Scale", scale)) transform.SetScale(scale);
            value = Value::FromTransform(transform);
            break;
        }
        default: return false;
        }
        return true;
    }
}
#endif
