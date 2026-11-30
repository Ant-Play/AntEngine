#pragma once

namespace Ant::Reflection
{
    class PreparedSceneObjectReferenceAccessTestAccess final
    {
    public:
        [[nodiscard]] static bool
        FailNextStateAllocationForTesting() noexcept;
        [[nodiscard]] static bool
        ClearStateAllocationFailureForTesting() noexcept;
    };
}
