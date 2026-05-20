#pragma once

#include <Ant/Math/Matrix.h>
#include <Ant/Math/PrecisionCast.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    struct RenderRelativeMatrixPair
    {
        Vector3d Origin = Vector3d::Zero();
        Matrix4x4f WorldToRender = Matrix4x4f::Identity();
        Matrix4x4f RenderToWorld = Matrix4x4f::Identity();
    };

    inline bool TryMakeRenderRelativeVector(
        const Vector3d& world,
        const Vector3d& origin,
        Vector3f& outVector) noexcept
    {
        const Vector3d relative = world - origin;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        if (!Ant::Math::TryRealToFloat(relative.X(), x)
            || !Ant::Math::TryRealToFloat(relative.Y(), y)
            || !Ant::Math::TryRealToFloat(relative.Z(), z))
        {
            return false;
        }

        outVector = Vector3f(x, y, z);
        return true;
    }

    inline Vector3f MakeRenderRelativeVector(const Vector3d& world, const Vector3d& origin) noexcept
    {
        Vector3f result = Vector3f::Zero();
        TryMakeRenderRelativeVector(world, origin, result);
        return result;
    }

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

    inline bool TryMakeRenderRelativeTransform(
        const Transform3d& world,
        const Vector3d& origin,
        Transform3f& outTransform) noexcept
    {
        Vector3f relativePosition = Vector3f::Zero();
        if (!TryMakeRenderRelativeVector(world.GetPosition(), origin, relativePosition))
        {
            return false;
        }

        outTransform = Transform3f(
            relativePosition,
            ToQuaternionf(world.GetRotation()),
            ToVector3f(world.GetScale()));
        return true;
    }

    inline Transform3f MakeRenderRelativeTransform(const Transform3d& world, const Vector3d& origin) noexcept
    {
        Transform3f result = Transform3f::Identity();
        TryMakeRenderRelativeTransform(world, origin, result);
        return result;
    }

    inline bool TryMakeRenderRelativeMatrixPair(
        const Matrix4x4d& world,
        const Vector3d& origin,
        RenderRelativeMatrixPair& outPair,
        double maxAbsValue = 16777216.0) noexcept
    {
        Matrix4x4f worldToRender = Matrix4x4f::Identity();
        if (!TryMakeRenderRelativeMatrix(world, origin, worldToRender, maxAbsValue))
        {
            return false;
        }

        Matrix4x4f renderToWorld = Matrix4x4f::Identity();
        if (!TrySafeCastMatrix(Matrix4x4d::Translation(origin), renderToWorld, static_cast<double>(std::numeric_limits<float>::max())))
        {
            return false;
        }

        outPair = RenderRelativeMatrixPair{ origin, worldToRender, renderToWorld };
        return true;
    }

    inline RenderRelativeMatrixPair MakeRenderRelativeMatrixPair(const Matrix4x4d& world, const Vector3d& origin) noexcept
    {
        RenderRelativeMatrixPair result;
        TryMakeRenderRelativeMatrixPair(world, origin, result);
        return result;
    }
}
