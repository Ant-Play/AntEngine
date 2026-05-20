#pragma once

#include <Ant/Math/Quaternion.h>
#include <Ant/Math/Vector.h>
#include <Ant/Math/VectorRegister.h>

#include <cstddef>

namespace Ant::Math
{
    struct SoAFloat3x4
    {
        VectorRegister4f X;
        VectorRegister4f Y;
        VectorRegister4f Z;

        static SoAFloat3x4 Load(const Vector3* values) noexcept
        {
            return SoAFloat3x4{
                VectorRegister4f::Make(
                    static_cast<float>(values[0].X()),
                    static_cast<float>(values[1].X()),
                    static_cast<float>(values[2].X()),
                    static_cast<float>(values[3].X())),
                VectorRegister4f::Make(
                    static_cast<float>(values[0].Y()),
                    static_cast<float>(values[1].Y()),
                    static_cast<float>(values[2].Y()),
                    static_cast<float>(values[3].Y())),
                VectorRegister4f::Make(
                    static_cast<float>(values[0].Z()),
                    static_cast<float>(values[1].Z()),
                    static_cast<float>(values[2].Z()),
                    static_cast<float>(values[3].Z()))
            };
        }

        void Store(Vector3* values) const noexcept
        {
            for (std::size_t index = 0; index < 4; ++index)
            {
                values[index] = Vector3(
                    static_cast<WorldReal>(X.Lane(index)),
                    static_cast<WorldReal>(Y.Lane(index)),
                    static_cast<WorldReal>(Z.Lane(index)));
            }
        }

        static SoAFloat3x4 Add(const SoAFloat3x4& a, const SoAFloat3x4& b) noexcept
        {
            return SoAFloat3x4{ a.X + b.X, a.Y + b.Y, a.Z + b.Z };
        }

        static SoAFloat3x4 Multiply(const SoAFloat3x4& a, const SoAFloat3x4& b) noexcept
        {
            return SoAFloat3x4{ a.X * b.X, a.Y * b.Y, a.Z * b.Z };
        }
    };

    struct SoAQuat4
    {
        VectorRegister4f X;
        VectorRegister4f Y;
        VectorRegister4f Z;
        VectorRegister4f W;

        static SoAQuat4 Load(const Quaternion* values) noexcept
        {
            return SoAQuat4{
                VectorRegister4f::Make(
                    static_cast<float>(values[0].X()),
                    static_cast<float>(values[1].X()),
                    static_cast<float>(values[2].X()),
                    static_cast<float>(values[3].X())),
                VectorRegister4f::Make(
                    static_cast<float>(values[0].Y()),
                    static_cast<float>(values[1].Y()),
                    static_cast<float>(values[2].Y()),
                    static_cast<float>(values[3].Y())),
                VectorRegister4f::Make(
                    static_cast<float>(values[0].Z()),
                    static_cast<float>(values[1].Z()),
                    static_cast<float>(values[2].Z()),
                    static_cast<float>(values[3].Z())),
                VectorRegister4f::Make(
                    static_cast<float>(values[0].W()),
                    static_cast<float>(values[1].W()),
                    static_cast<float>(values[2].W()),
                    static_cast<float>(values[3].W()))
            };
        }

        void Store(Quaternion* values) const noexcept
        {
            for (std::size_t index = 0; index < 4; ++index)
            {
                values[index] = Quaternion(
                    static_cast<WorldReal>(X.Lane(index)),
                    static_cast<WorldReal>(Y.Lane(index)),
                    static_cast<WorldReal>(Z.Lane(index)),
                    static_cast<WorldReal>(W.Lane(index)));
            }
        }

        static SoAQuat4 Multiply(const SoAQuat4& a, const SoAQuat4& b) noexcept
        {
            return SoAQuat4{
                (b.W * a.X) + (b.X * a.W) + (b.Y * a.Z) - (b.Z * a.Y),
                (b.W * a.Y) - (b.X * a.Z) + (b.Y * a.W) + (b.Z * a.X),
                (b.W * a.Z) + (b.X * a.Y) - (b.Y * a.X) + (b.Z * a.W),
                (b.W * a.W) - (b.X * a.X) - (b.Y * a.Y) - (b.Z * a.Z)
            };
        }
    };
}
