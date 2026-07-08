#pragma once

#include "Misc/Guid.h"

#include <string_view>

namespace Ant::Core
{
    class ReferenceCollector
    {
    public:
        virtual ~ReferenceCollector() = default;
        virtual void AddObjectReference(
            std::string_view owner,
            std::string_view referenceName,
            Ant::Guid id) = 0;
        virtual void AddAssetReference(
            std::string_view owner,
            std::string_view referenceName,
            std::string_view assetPath) = 0;
    };

    class ReferenceEnumerable
    {
    public:
        virtual ~ReferenceEnumerable() = default;
        virtual void CollectReferences(ReferenceCollector& collector) const = 0;
    };
}
