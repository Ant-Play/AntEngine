#pragma once

#include "Misc/Result.h"
#include "RHIDevice.h"

#include <filesystem>

namespace Ant::Sandbox
{
    [[nodiscard]] Ant::Status RunNormalProof(
        Ant::RHI::RHIBackendType backend,
        const std::filesystem::path& capturePath);
}
