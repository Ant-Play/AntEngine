#include "EditorAxisFormula.h"

#include <charconv>
#include <cmath>
#include <numbers>

namespace Ant::Editor
{
    double AxisFormula::Evaluate(double original) const noexcept
    {
        if(operation==Operation::Add) return original+operand;
        if(operation==Operation::Multiply) return original*operand;
        return operand;
    }

    namespace
    {
        using Result=Ant::Result<AxisFormula,std::string>;
        using Operation=AxisFormula::Operation;
        struct Quantity { double value=0; bool measured=false; };

        // Bounded grammar for the Details panel. Unsuffixed numbers are in
        // native units in sums, and dimensionless factors in products.
        class Parser final
        {
        public:
            Parser(int row,std::string_view input):m_Row(row),m_Rest(input) {}

            Result Parse()
            {
                if(m_Row<0 || m_Row>2 || m_Rest.size()>160) return Result::Failure("Invalid axis or expression length");
                const auto op=Take("+=")?'+':Take("-=")?'-':Take("*=")?'*':Take("/=")?'/':'=';
                const auto q=Sum(0);
                if(m_Error) return Result::Failure(m_Error);
                SkipSpaces();
                if(!m_Rest.empty()) return Result::Failure("Check the unit or missing operator");
                if(op=='*' || op=='/')
                {
                    if(q.measured) return Result::Failure("Use a number without units as a factor");
                    if(op=='/' && q.value==0.) return Result::Failure("Cannot divide by zero");
                    const auto factor=op=='/'?1./q.value:q.value;
                    if(!std::isfinite(factor)) return Result::Failure("Factor is out of range");
                    return Result::Success({Operation::Multiply,factor});
                }
                return Result::Success({op=='='?Operation::Set:Operation::Add,op=='-'?-q.value:q.value});
            }

        private:
            int m_Row;
            std::string_view m_Rest;
            const char* m_Error=nullptr;

            void SkipSpaces()
            {
                while(!m_Rest.empty() && (m_Rest.front()==' ' || m_Rest.front()=='\t'))
                    m_Rest.remove_prefix(1);
            }

            bool Take(std::string_view token)
            {
                SkipSpaces();
                if(!m_Rest.starts_with(token)) return false;
                m_Rest.remove_prefix(token.size());
                return true;
            }

            Quantity Fail(const char* message)
            {
                if(!m_Error) m_Error=message;
                return {};
            }

            Quantity Checked(double value,bool measured)
            {
                if(!std::isfinite(value)) return Fail("Result is out of range");
                return {value,measured};
            }

            Quantity Sum(int depth)
            {
                auto left=Product(depth);
                while(!m_Error)
                {
                    const bool negative=Take("-");
                    if(!negative && !Take("+")) break;
                    const auto right=Product(depth);
                    left=Checked(left.value+(negative?-right.value:right.value),left.measured||right.measured);
                }
                return left;
            }

            Quantity Product(int depth)
            {
                auto left=Term(depth);
                while(!m_Error)
                {
                    const bool divide=Take("/");
                    if(!divide && !Take("*")) break;
                    const auto right=Term(depth);
                    if(divide && right.value==0.) return Fail("Cannot divide by zero");
                    if(right.measured && divide!=left.measured) return Fail("Incompatible units");
                    left=Checked(divide?left.value/right.value:left.value*right.value,left.measured!=right.measured);
                }
                return left;
            }

            Quantity Term(int depth)
            {
                if(depth>=12) return Fail("Too many nested parentheses");
                const bool negative=Take("-");
                if(!negative) Take("+");
                Quantity q;
                if(Take("("))
                {
                    q=Sum(depth+1);
                    if(!Take(")")) return Fail("Expected closing parenthesis");
                }
                else if(Take("pi")) q.value=std::numbers::pi;
                else
                {
                    if(m_Rest.empty() || m_Rest.front()=='-') return Fail("Expected a number");
                    const auto result=std::from_chars(m_Rest.data(),m_Rest.data()+m_Rest.size(),q.value);
                    if(result.ec!=std::errc{} || !std::isfinite(q.value)) return Fail("Expected a finite number");
                    m_Rest.remove_prefix(static_cast<std::size_t>(result.ptr-m_Rest.data()));
                }
                if(negative) q.value=-q.value;
                if(!q.measured)
                {
                    if(m_Row==0)
                    {
                        if(Take("mm")) return Checked(q.value*.001,true);
                        if(Take("cm")) return Checked(q.value*.01,true);
                        if(Take("m")) return Checked(q.value,true);
                    }
                    if(m_Row==1)
                    {
                        if(Take("deg") || Take("\xc2\xb0")) return Checked(q.value,true);
                        if(Take("rad")) return Checked(q.value*(180./std::numbers::pi),true);
                    }
                    if(Take("%")) return Checked(q.value*.01,false);
                    if(m_Row==2) Take("x");
                }
                return q;
            }
        };
    }

    Ant::Result<AxisFormula,std::string> ParseAxisFormula(int cell,std::string_view input)
    {
        if(cell<0 || cell>8) return Result::Failure("Invalid transform axis");
        return Parser(cell/3,input).Parse();
    }
}
