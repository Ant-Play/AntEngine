#pragma once

#include "Misc/Result.h"

#include <string>
#include <string_view>

namespace Ant::Editor
{
    class EditorContext;

    // Literal inputs set an axis on every actor. Compound assignments are
    // evaluated against each actor individually and preserve mixed values.
    struct AxisFormula
    {
        enum class Operation { Set, Add, Multiply };
        Operation operation=Operation::Set;
        double operand=0;
        [[nodiscard]] double Evaluate(double original) const noexcept;
    };

    [[nodiscard]] Ant::Result<AxisFormula,std::string> ParseAxisFormula(int cell,std::string_view input);
    [[nodiscard]] Ant::Status ApplyAxisFormula(EditorContext&,int cell,const AxisFormula&,
                                              bool proportional,bool preview);
}
