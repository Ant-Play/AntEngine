#pragma once

#include "Logging/LogField.h"
#include "Misc/Format.h"

#include <string>
#include <utility>

namespace Ant::Core
{
    template <typename TValue>
    LogField MakeLogField(std::string name, const TValue& value)
    {
        return LogField{std::move(name), FormatCoreMessage("{}", value)};
    }
}

#define ANT_LOG_FIELD(Name, Value) ::Ant::Core::MakeLogField(Name, Value)
