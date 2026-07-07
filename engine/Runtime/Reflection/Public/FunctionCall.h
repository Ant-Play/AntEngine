#pragma once

#include "PropertyValue.h"

#include <string>

namespace Ant::Reflection
{
    struct FunctionCallResult
    {
        bool m_bSuccess = false;
        PropertyValue m_ReturnValue;
        std::string m_Message;

        static FunctionCallResult Success(PropertyValue returnValue = PropertyValue::None())
        {
            return FunctionCallResult{
                .m_bSuccess = true,
                .m_ReturnValue = std::move(returnValue),
            };
        }

        static FunctionCallResult Failure(std::string message)
        {
            return FunctionCallResult{
                .m_bSuccess = false,
                .m_Message = std::move(message),
            };
        }
    };
}
