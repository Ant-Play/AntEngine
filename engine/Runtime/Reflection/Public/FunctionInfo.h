#pragma once

#include "FunctionCall.h"
#include "PropertyFlags.h"
#include "PropertyValue.h"

#include <functional>
#include <initializer_list>
#include <span>
#include <string>
#include <vector>

namespace Ant::Reflection
{
    struct FunctionArgumentInfo
    {
        std::string m_Name;
        PropertyValueType m_Type = PropertyValueType::Unsupported;
    };

    class FunctionInfo final
    {
    public:
        using NativeCallback = std::function<FunctionCallResult(void*, std::span<const PropertyValue>)>;

        FunctionInfo(
            std::string name,
            FunctionFlags flags,
            std::vector<FunctionArgumentInfo> arguments,
            PropertyValueType returnType,
            NativeCallback callback);

        [[nodiscard]] const std::string& GetName() const noexcept;
        [[nodiscard]] FunctionFlags GetFlags() const noexcept;
        [[nodiscard]] const std::vector<FunctionArgumentInfo>& GetArguments() const noexcept;
        [[nodiscard]] PropertyValueType GetReturnType() const noexcept;
        [[nodiscard]] bool HasFlag(FunctionFlags flag) const noexcept;

        [[nodiscard]] FunctionCallResult Invoke(void* object, std::span<const PropertyValue> arguments) const;
        [[nodiscard]] FunctionCallResult Invoke(void* object, std::initializer_list<PropertyValue> arguments) const;

    private:
        std::string m_Name;
        FunctionFlags m_Flags = FunctionFlags::None;
        std::vector<FunctionArgumentInfo> m_Arguments;
        PropertyValueType m_ReturnType = PropertyValueType::None;
        NativeCallback m_Callback;
    };
}
