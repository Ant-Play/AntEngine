#pragma once

#include "StaticMeshAsset.h"
#include "Templates/SharedPtr.h"

namespace Ant::Editor::Studio
{
    [[nodiscard]] Ant::SharedPtr<Asset::StaticMeshAsset> BeveledBox();
    [[nodiscard]] Ant::SharedPtr<Asset::StaticMeshAsset> Cylinder();
    [[nodiscard]] Ant::SharedPtr<Asset::StaticMeshAsset> Plane();
}
