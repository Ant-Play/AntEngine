#pragma once

#include "PropertyValue.h"
#include "Serialization/Json.h"

#include <filesystem>
#include <initializer_list>
#include <string_view>

namespace Ant::Editor::CommandJson
{
    using Json = Ant::Json::Value;
    using JsonType = Ant::Json::ValueType;

    const Json& Field(const Json& object, std::string_view key);
    const Json* OptionalField(const Json& object, std::string_view key);
    const std::string& String(const Json& value);
    void CheckFields(const Json& object, std::initializer_list<std::string_view> allowed);
    std::filesystem::path Path(const std::string& text);
    std::string PathText(const std::filesystem::path& path);
    Ant::Math::Transform ReadTransform(const Json& value, Ant::Math::Transform base);
    Ant::Reflection::PropertyValue ReadProperty(Ant::Reflection::PropertyValueType type, const Json& value);
    Json WriteProperty(const Ant::Reflection::PropertyValue& value);
}
