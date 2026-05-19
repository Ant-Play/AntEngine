#pragma once

#include <Ant/Math/Matrix.h>
#include <Ant/Math/PrecisionCast.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    inline bool TrySafeCastMatrix(
        const Matrix4x4d& source,
        Matrix4x4f& outMatrix,
        double maxAbsValue = 16777216.0) noexcept
    {
        for (int row = 0; row < 4; ++row)
        {
            for (int column = 0; column < 4; ++column)
            {
                const double value = source.At(row, column);
                if (!std::isfinite(value) || Ant::Math::Abs(value) > maxAbsValue)
                {
                    return false;
                }
            }
        }

        outMatrix = ToMatrix4x4f(source);
        return true;
    }

    inline bool TryMakeRenderRelativeMatrix(
        const Matrix4x4d& world,
        const Vector3d& origin,
        Matrix4x4f& outMatrix,
        double maxAbsValue = 16777216.0) noexcept
    {
        const Matrix4x4d relative(
            world.At(0, 0), world.At(0, 1), world.At(0, 2), world.At(0, 3),
            world.At(1, 0), world.At(1, 1), world.At(1, 2), world.At(1, 3),
            world.At(2, 0), world.At(2, 1), world.At(2, 2), world.At(2, 3),
            world.At(3, 0) - origin.X(), world.At(3, 1) - origin.Y(), world.At(3, 2) - origin.Z(), world.At(3, 3));

        return TrySafeCastMatrix(relative, outMatrix, maxAbsValue);
    }

    inline Matrix4x4f MakeRenderRelativeMatrix(const Matrix4x4d& world, const Vector3d& origin) noexcept
    {
        Matrix4x4f result = Matrix4x4f::Identity();
        TryMakeRenderRelativeMatrix(world, origin, result);
        return result;
    }

    inline bool TryMakeRenderRelativeInverseMatrix(
        const Matrix4x4d& inverseWorld,
        const Vector3d& origin,
        Matrix4x4f& outMatrix,
        double maxAbsValue = 16777216.0) noexcept
    {
        const Vector3d relativeTranslation = inverseWorld.TransformPoint(origin);
        const Matrix4x4d relativeInverse(
            inverseWorld.At(0, 0), inverseWorld.At(0, 1), inverseWorld.At(0, 2), inverseWorld.At(0, 3),
            inverseWorld.At(1, 0), inverseWorld.At(1, 1), inverseWorld.At(1, 2), inverseWorld.At(1, 3),
            inverseWorld.At(2, 0), inverseWorld.At(2, 1), inverseWorld.At(2, 2), inverseWorld.At(2, 3),
            relativeTranslation.X(), relativeTranslation.Y(), relativeTranslation.Z(), inverseWorld.At(3, 3));

        return TrySafeCastMatrix(relativeInverse, outMatrix, maxAbsValue);
    }

    inline Matrix4x4f MakeRenderRelativeInverseMatrix(const Matrix4x4d& inverseWorld, const Vector3d& origin) noexcept
    {
        Matrix4x4f result = Matrix4x4f::Identity();
        TryMakeRenderRelativeInverseMatrix(inverseWorld, origin, result);
        return result;
    }
}
