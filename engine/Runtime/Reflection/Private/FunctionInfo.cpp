#include "FunctionInfo.h"

#include <utility>

namespace Ant::Reflection
{
    FunctionInfo::FunctionInfo(
        std::string name,
        FunctionFlags flags,
        std::vector<FunctionArgumentInfo> arguments,
        PropertyValueType returnType,
        NativeCallback callback)
        : m_Name(std::move(name))
        , m_Flags(flags)
        , m_Arguments(std::move(arguments))
        , m_ReturnType(returnType)
        , m_Callback(std::move(callback))
    {
    }

    const std::string& FunctionInfo::GetName() const noexcept
    {
        return m_Name;
    }

    FunctionFlags FunctionInfo::GetFlags() const noexcept
    {
        return m_Flags;
    }

    const std::vector<FunctionArgumentInfo>& FunctionInfo::GetArguments() const noexcept
    {
        return m_Arguments;
    }

    PropertyValueType FunctionInfo::GetReturnType() const noexcept
    {
        return m_ReturnType;
    }

    bool FunctionInfo::HasFlag(FunctionFlags flag) const noexcept
    {
        return (m_Flags & flag) != FunctionFlags::None;
    }

    FunctionCallResult FunctionInfo::Invoke(void* object, std::span<const PropertyValue> arguments) const
    {
        if (m_Callback == nullptr)
        {
            return FunctionCallResult::Failure("function '" + m_Name + "' has no native callback");
        }

        if (arguments.size() != m_Arguments.size())
        {
            return FunctionCallResult::Failure("function '" + m_Name + "' argument count mismatch");
        }

        for (std::size_t argumentIndex = 0; argumentIndex < arguments.size(); ++argumentIndex)
        {
            if (arguments[argumentIndex].GetType() != m_Arguments[argumentIndex].m_Type)
            {
                return FunctionCallResult::Failure(
                    "function '" + m_Name + "' argument '" + m_Arguments[argumentIndex].m_Name + "' type mismatch");
            }
        }

        return m_Callback(object, arguments);
    }

    FunctionCallResult FunctionInfo::Invoke(void* object, std::initializer_list<PropertyValue> arguments) const
    {
        std::vector<PropertyValue> copiedArguments(arguments);
        return Invoke(object, std::span<const PropertyValue>(copiedArguments.data(), copiedArguments.size()));
    }
}
