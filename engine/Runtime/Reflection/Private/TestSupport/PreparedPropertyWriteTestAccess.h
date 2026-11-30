#pragma once

namespace Ant::Reflection
{
    class PreparedPropertyWriteTestAccess final
    {
    public:
        [[nodiscard]] static bool
        FailNextStateAllocationForTesting() noexcept;

        [[nodiscard]] static bool
        ClearStateAllocationFailureForTesting() noexcept;
    };
}
