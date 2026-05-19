#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/Transform.h>
#include <Ant/Math/Vector.h>

namespace Ant::Math
{
    template <SupportedReal T>
    class TTranslationTransform3
    {
    public:
        using FReal = T;
        using TransformType = TTransform<T>;
        using VectorType = TVector3<T>;

        constexpr TTranslationTransform3() noexcept = default;

        constexpr explicit TTranslationTransform3(const VectorType& offset) noexcept
            : m_Offset(offset)
        {
        }

        template <SupportedReal U>
        constexpr explicit TTranslationTransform3(const TVector3<U>& offset) noexcept
            : m_Offset(offset.template Cast<T>())
        {
        }

        constexpr const VectorType& Offset() const noexcept { return m_Offset; }

        constexpr VectorType TransformPoint(const VectorType& point) const noexcept
        {
            return point + m_Offset;
        }

        template <SupportedReal U>
        constexpr TVector3<U> TransformPoint(const TVector3<U>& point) const noexcept
        {
            return TransformPoint(point.template Cast<T>()).template Cast<U>();
        }

        constexpr VectorType TransformVector(const VectorType& vector) const noexcept
        {
            return vector;
        }

        template <SupportedReal U>
        constexpr TVector3<U> TransformVector(const TVector3<U>& vector) const noexcept
        {
            return TransformVector(vector.template Cast<T>()).template Cast<U>();
        }

        constexpr TTranslationTransform3 Inversed() const noexcept
        {
            return TTranslationTransform3(-m_Offset);
        }

        constexpr TransformType ToTransform() const noexcept
        {
            return TransformType(m_Offset, TQuat<T>::Identity(), VectorType(T{ 1 }, T{ 1 }, T{ 1 }));
        }

    private:
        VectorType m_Offset = VectorType::Zero();
    };

    template <SupportedReal T>
    class TScaleTransform3
    {
    public:
        using FReal = T;
        using TransformType = TTransform<T>;
        using VectorType = TVector3<T>;

        constexpr TScaleTransform3() noexcept = default;

        constexpr explicit TScaleTransform3(const VectorType& scale) noexcept
            : m_Scale(scale)
        {
        }

        template <SupportedReal U>
        constexpr explicit TScaleTransform3(const TVector3<U>& scale) noexcept
            : m_Scale(scale.template Cast<T>())
        {
        }

        constexpr const VectorType& Scale() const noexcept { return m_Scale; }

        constexpr VectorType TransformPoint(const VectorType& point) const noexcept
        {
            return ScaleVector(point, m_Scale);
        }

        template <SupportedReal U>
        constexpr TVector3<U> TransformPoint(const TVector3<U>& point) const noexcept
        {
            return TransformPoint(point.template Cast<T>()).template Cast<U>();
        }

        constexpr VectorType TransformVector(const VectorType& vector) const noexcept
        {
            return ScaleVector(vector, m_Scale);
        }

        template <SupportedReal U>
        constexpr TVector3<U> TransformVector(const TVector3<U>& vector) const noexcept
        {
            return TransformVector(vector.template Cast<T>()).template Cast<U>();
        }

        constexpr TScaleTransform3 Inversed() const noexcept
        {
            return TScaleTransform3(SafeReciprocal(m_Scale));
        }

        constexpr TransformType ToTransform() const noexcept
        {
            return TransformType(VectorType::Zero(), TQuat<T>::Identity(), m_Scale);
        }

    private:
        static constexpr VectorType ScaleVector(const VectorType& value, const VectorType& scale) noexcept
        {
            return VectorType(value.X() * scale.X(), value.Y() * scale.Y(), value.Z() * scale.Z());
        }

        static constexpr T SafeReciprocal(T value) noexcept
        {
            return RealNearlyZero(value) ? T{} : (T{ 1 } / value);
        }

        static constexpr VectorType SafeReciprocal(const VectorType& value) noexcept
        {
            return VectorType(SafeReciprocal(value.X()), SafeReciprocal(value.Y()), SafeReciprocal(value.Z()));
        }

        VectorType m_Scale = VectorType(T{ 1 }, T{ 1 }, T{ 1 });
    };

    template <SupportedReal T>
    class TRotationTransform3
    {
    public:
        using FReal = T;
        using QuatType = TQuat<T>;
        using TransformType = TTransform<T>;
        using VectorType = TVector3<T>;

        constexpr TRotationTransform3() noexcept = default;

        explicit TRotationTransform3(const QuatType& rotation) noexcept
            : m_Rotation(rotation.Normalized())
        {
        }

        template <SupportedReal U>
        explicit TRotationTransform3(const TQuat<U>& rotation) noexcept
            : m_Rotation(rotation.template Cast<T>().Normalized())
        {
        }

        constexpr const QuatType& Rotation() const noexcept { return m_Rotation; }

        VectorType TransformPoint(const VectorType& point) const noexcept
        {
            return m_Rotation.RotateVector(point);
        }

        template <SupportedReal U>
        TVector3<U> TransformPoint(const TVector3<U>& point) const noexcept
        {
            return TransformPoint(point.template Cast<T>()).template Cast<U>();
        }

        VectorType TransformVector(const VectorType& vector) const noexcept
        {
            return m_Rotation.RotateVector(vector);
        }

        template <SupportedReal U>
        TVector3<U> TransformVector(const TVector3<U>& vector) const noexcept
        {
            return TransformVector(vector.template Cast<T>()).template Cast<U>();
        }

        TRotationTransform3 Inversed() const noexcept
        {
            return TRotationTransform3(m_Rotation.Inversed());
        }

        constexpr TransformType ToTransform() const noexcept
        {
            return TransformType(VectorType::Zero(), m_Rotation, VectorType(T{ 1 }, T{ 1 }, T{ 1 }));
        }

    private:
        QuatType m_Rotation = QuatType::Identity();
    };

    template <SupportedReal T>
    class TRigidTransform3
    {
    public:
        using FReal = T;
        using QuatType = TQuat<T>;
        using TransformType = TTransform<T>;
        using VectorType = TVector3<T>;

        constexpr TRigidTransform3() noexcept = default;

        TRigidTransform3(const VectorType& translation, const QuatType& rotation) noexcept
            : m_Translation(translation)
            , m_Rotation(rotation.Normalized())
        {
        }

        template <SupportedReal U>
        TRigidTransform3(const TVector3<U>& translation, const TQuat<U>& rotation) noexcept
            : m_Translation(translation.template Cast<T>())
            , m_Rotation(rotation.template Cast<T>().Normalized())
        {
        }

        constexpr const VectorType& Translation() const noexcept { return m_Translation; }
        constexpr const QuatType& Rotation() const noexcept { return m_Rotation; }

        VectorType TransformPoint(const VectorType& point) const noexcept
        {
            return TransformVector(point) + m_Translation;
        }

        template <SupportedReal U>
        TVector3<U> TransformPoint(const TVector3<U>& point) const noexcept
        {
            return TransformPoint(point.template Cast<T>()).template Cast<U>();
        }

        VectorType TransformVector(const VectorType& vector) const noexcept
        {
            return m_Rotation.RotateVector(vector);
        }

        template <SupportedReal U>
        TVector3<U> TransformVector(const TVector3<U>& vector) const noexcept
        {
            return TransformVector(vector.template Cast<T>()).template Cast<U>();
        }

        TRigidTransform3 Inversed() const noexcept
        {
            const QuatType inverseRotation = m_Rotation.Inversed();
            return TRigidTransform3(inverseRotation.RotateVector(-m_Translation), inverseRotation);
        }

        constexpr TransformType ToTransform() const noexcept
        {
            return TransformType(m_Translation, m_Rotation, VectorType(T{ 1 }, T{ 1 }, T{ 1 }));
        }

        static TRigidTransform3 FromTransform(const TransformType& transform) noexcept
        {
            return TRigidTransform3(transform.GetPosition(), transform.GetRotation());
        }

    private:
        VectorType m_Translation = VectorType::Zero();
        QuatType m_Rotation = QuatType::Identity();
    };

    template <SupportedReal T>
    inline TRigidTransform3<T> Compose(const TTranslationTransform3<T>& parent, const TRotationTransform3<T>& child) noexcept
    {
        return TRigidTransform3<T>(parent.Offset(), child.Rotation());
    }

    template <SupportedReal T>
    inline TRigidTransform3<T> Compose(const TRigidTransform3<T>& parent, const TRigidTransform3<T>& child) noexcept
    {
        return TRigidTransform3<T>(
            parent.TransformPoint(child.Translation()),
            child.Rotation() * parent.Rotation());
    }

    using TranslationTransform3 = TTranslationTransform3<WorldReal>;
    using TranslationTransform3f = TTranslationTransform3<RenderReal>;
    using TranslationTransform3d = TTranslationTransform3<double>;

    using ScaleTransform3 = TScaleTransform3<WorldReal>;
    using ScaleTransform3f = TScaleTransform3<RenderReal>;
    using ScaleTransform3d = TScaleTransform3<double>;

    using RotationTransform3 = TRotationTransform3<WorldReal>;
    using RotationTransform3f = TRotationTransform3<RenderReal>;
    using RotationTransform3d = TRotationTransform3<double>;

    using RigidTransform3 = TRigidTransform3<WorldReal>;
    using RigidTransform3f = TRigidTransform3<RenderReal>;
    using RigidTransform3d = TRigidTransform3<double>;
}
