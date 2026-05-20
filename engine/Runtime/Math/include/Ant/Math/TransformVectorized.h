#pragma once

#include <Ant/Math/Transform.h>
#include <Ant/Math/VectorRegister.h>

namespace Ant::Math
{
    class TransformVectorized
    {
    public:
        VectorRegister4f Rotation = VectorRegister4f::Make(0.0f, 0.0f, 0.0f, 1.0f);
        VectorRegister4f Translation = VectorRegister4f::Make(0.0f, 0.0f, 0.0f, 1.0f);
        VectorRegister4f Scale3D = VectorRegister4f::Make(1.0f, 1.0f, 1.0f, 0.0f);

        TransformVectorized() noexcept = default;

        TransformVectorized(VectorRegister4f rotation, VectorRegister4f translation, VectorRegister4f scale3D) noexcept
            : Rotation(rotation)
            , Translation(translation)
            , Scale3D(scale3D)
        {
        }

        static TransformVectorized FromTransform(const Transform& transform) noexcept
        {
            return TransformVectorized(
                MakeRotationRegister(transform.GetRotation()),
                MakeTranslationRegister(transform.GetPosition()),
                MakeScaleRegister(transform.GetScale()));
        }

        Transform ToTransform() const noexcept
        {
            return Transform(ToVector3(Translation), ToQuaternion(Rotation), ToVector3(Scale3D));
        }

        static TransformVectorized Blend(
            const TransformVectorized& transformA,
            const TransformVectorized& transformB,
            WorldReal alpha) noexcept
        {
            return FromTransform(Transform::Blend(transformA.ToTransform(), transformB.ToTransform(), alpha));
        }

        static TransformVectorized Multiply(
            const TransformVectorized& transformA,
            const TransformVectorized& transformB) noexcept
        {
            return FromTransform(transformA.ToTransform() * transformB.ToTransform());
        }

        Vector3 TransformPosition(const Vector3& point) const noexcept
        {
            return ToTransform().TransformPoint(point);
        }

        Vector3 TransformVector(const Vector3& vector) const noexcept
        {
            return ToTransform().TransformVector(vector);
        }

    private:
        static VectorRegister4f MakeRotationRegister(const Quaternion& rotation) noexcept
        {
            return VectorRegister4f::Make(
                static_cast<float>(rotation.X()),
                static_cast<float>(rotation.Y()),
                static_cast<float>(rotation.Z()),
                static_cast<float>(rotation.W()));
        }

        static VectorRegister4f MakeTranslationRegister(const Vector3& translation) noexcept
        {
            return VectorRegister4f::Make(
                static_cast<float>(translation.X()),
                static_cast<float>(translation.Y()),
                static_cast<float>(translation.Z()),
                1.0f);
        }

        static VectorRegister4f MakeScaleRegister(const Vector3& scale) noexcept
        {
            return VectorRegister4f::Make(
                static_cast<float>(scale.X()),
                static_cast<float>(scale.Y()),
                static_cast<float>(scale.Z()),
                0.0f);
        }

        static Vector3 ToVector3(const VectorRegister4f& value) noexcept
        {
            return Vector3(
                static_cast<WorldReal>(value.Lane(0)),
                static_cast<WorldReal>(value.Lane(1)),
                static_cast<WorldReal>(value.Lane(2)));
        }

        static Quaternion ToQuaternion(const VectorRegister4f& value) noexcept
        {
            return Quaternion(
                static_cast<WorldReal>(value.Lane(0)),
                static_cast<WorldReal>(value.Lane(1)),
                static_cast<WorldReal>(value.Lane(2)),
                static_cast<WorldReal>(value.Lane(3))).Normalized();
        }
    };
}
