#pragma once

#include "ProjectShaderPack.h"

namespace Ant::Render
{
    void ValidateProjectRasterLinkage(const ProjectRasterPass& pass, RHI::ShaderBytecode vertex, RHI::ShaderBytecode pixel);
}
