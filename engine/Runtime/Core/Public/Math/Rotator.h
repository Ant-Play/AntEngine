#pragma once

#include "Math/Angle.h"
#include "Math/Matrix.h"
#include "Math/RealTypes.h"
#include "Math/Vector.h"

#include <cmath>
#include <cstdint>

namespace Ant::Math
{
    template <SupportedReal T>
    class TQuat;

    template <SupportedReal T>
    class TRotator
    {
    public:
        using RealType = T;
        using ValueType = T;

        constexpr TRotator() noexcept = default;
        constexpr TRotator(T pitchDegrees, T yawDegrees, T rollDegrees) noexcept
            : m_Pitch(pitchDegrees)
            , m_Yaw(yawDegrees)
            , m_Roll(rollDegrees)
        {
        }

        constexpr T Pitch() const noexcept { return m_Pitch; }
        constexpr T Yaw() const noexcept { return m_Yaw; }
        constexpr T Roll() const noexcept { return m_Roll; }

        static constexpr T ClampAxis(T angleDegrees) noexcept
        {
            return Ant::Math::ClampAxis(angleDegrees);
        }

        static constexpr T NormalizeAxis(T angleDegrees) noexcept
        {
            return Ant::Math::NormalizeAxis(angleDegrees);
        }

        constexpr TRotator Normalized() const noexcept
        {
            return TRotator(
                NormalizeAxis(m_Pitch),
                NormalizeAxis(m_Yaw),
                NormalizeAxis(m_Roll));
        }

        constexpr TRotator GetNormalized() const noexcept
        {
            return Normalized();
        }

        constexpr TRotator GetDenormalized() const noexcept
        {
            return TRotator(
                ClampAxis(m_Pitch),
                ClampAxis(m_Yaw),
                ClampAxis(m_Roll));
        }

        constexpr TRotator Clamp() const noexcept
        {
            return GetDenormalized();
        }

        constexpr void Normalize() noexcept
        {
            m_Pitch = NormalizeAxis(m_Pitch);
            m_Yaw = NormalizeAxis(m_Yaw);
            m_Roll = NormalizeAxis(m_Roll);
        }

        constexpr bool Equals(const TRotator& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::Abs(NormalizeAxis(m_Pitch - other.m_Pitch)) <= tolerance
                && Ant::Math::Abs(NormalizeAxis(m_Yaw - other.m_Yaw)) <= tolerance
                && Ant::Math::Abs(NormalizeAxis(m_Roll - other.m_Roll)) <= tolerance;
        }

        bool EqualsOrientation(const TRotator& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept;

        TQuat<T> Quaternion() const noexcept;

        TVector3<T> Vector() const noexcept
        {
            const T pitchRadians = ToRadians(m_Pitch);
            const T yawRadians = ToRadians(m_Yaw);
            const T cp = static_cast<T>(std::cos(pitchRadians));
            const T sp = static_cast<T>(std::sin(pitchRadians));
            const T cy = static_cast<T>(std::cos(yawRadians));
            const T sy = static_cast<T>(std::sin(yawRadians));
            return TVector3<T>(cp * cy, cp * sy, sp);
        }

        constexpr TVector3<T> Euler() const noexcept
        {
            return TVector3<T>(m_Roll, m_Pitch, m_Yaw);
        }

        TVector3<T> RotateVector(const TVector3<T>& vector) const noexcept;
        TVector3<T> UnrotateVector(const TVector3<T>& vector) const noexcept;
        TRotator GetInverse() const noexcept;
        TRotator Inverse() const noexcept { return GetInverse(); }

        TRotator GridSnap(const TRotator& rotGrid) const noexcept
        {
            return TRotator(
                Ant::Math::GridSnap(m_Pitch, rotGrid.m_Pitch),
                Ant::Math::GridSnap(m_Yaw, rotGrid.m_Yaw),
                Ant::Math::GridSnap(m_Roll, rotGrid.m_Roll));
        }

        constexpr void GetWindingAndRemainder(TRotator& winding, TRotator& remainder) const noexcept
        {
            remainder = GetNormalized();
            winding = TRotator(
                m_Pitch - remainder.m_Pitch,
                m_Yaw - remainder.m_Yaw,
                m_Roll - remainder.m_Roll);
        }

        constexpr TRotator Add(T deltaPitch, T deltaYaw, T deltaRoll) const noexcept
        {
            return TRotator(m_Pitch + deltaPitch, m_Yaw + deltaYaw, m_Roll + deltaRoll);
        }

        constexpr bool IsZero() const noexcept
        {
            return Ant::Math::RealNearlyZero(ClampAxis(m_Pitch), RealTraits<T>::KindaSmallNumber)
                && Ant::Math::RealNearlyZero(ClampAxis(m_Yaw), RealTraits<T>::KindaSmallNumber)
                && Ant::Math::RealNearlyZero(ClampAxis(m_Roll), RealTraits<T>::KindaSmallNumber);
        }

        constexpr T GetComponentForAxis(MatrixAxis axis) const noexcept
        {
            switch (axis)
            {
            case MatrixAxis::X:
                return m_Roll;
            case MatrixAxis::Y:
                return m_Pitch;
            case MatrixAxis::Z:
                return m_Yaw;
            case MatrixAxis::None:
            default:
                return T{};
            }
        }

        constexpr void SetComponentForAxis(MatrixAxis axis, T component) noexcept
        {
            switch (axis)
            {
            case MatrixAxis::X:
                m_Roll = component;
                break;
            case MatrixAxis::Y:
                m_Pitch = component;
                break;
            case MatrixAxis::Z:
                m_Yaw = component;
                break;
            case MatrixAxis::None:
            default:
                break;
            }
        }

        bool ContainsNaN() const noexcept
        {
            return std::isnan(m_Pitch) || std::isnan(m_Yaw) || std::isnan(m_Roll)
                || !std::isfinite(m_Pitch) || !std::isfinite(m_Yaw) || !std::isfinite(m_Roll);
        }

        static constexpr TRotator MakeFromEuler(const TVector3<T>& euler) noexcept
        {
            return TRotator(euler.Y(), euler.Z(), euler.X());
        }

        constexpr void SetClosestToMe(TRotator& makeClosest) const noexcept
        {
            makeClosest.m_Pitch = m_Pitch + NormalizeAxis(makeClosest.m_Pitch - m_Pitch);
            makeClosest.m_Yaw = m_Yaw + NormalizeAxis(makeClosest.m_Yaw - m_Yaw);
            makeClosest.m_Roll = m_Roll + NormalizeAxis(makeClosest.m_Roll - m_Roll);
        }

        constexpr bool IsNearlyZero(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyZero(m_Pitch, tolerance)
                && Ant::Math::RealNearlyZero(m_Yaw, tolerance)
                && Ant::Math::RealNearlyZero(m_Roll, tolerance);
        }

        constexpr bool IsNearlyEqual(const TRotator& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(m_Pitch, other.m_Pitch, tolerance)
                && Ant::Math::RealNearlyEqual(m_Yaw, other.m_Yaw, tolerance)
                && Ant::Math::RealNearlyEqual(m_Roll, other.m_Roll, tolerance);
        }

        template <SupportedReal U>
        constexpr TRotator<U> Cast() const noexcept
        {
            return TRotator<U>(
                static_cast<U>(m_Pitch),
                static_cast<U>(m_Yaw),
                static_cast<U>(m_Roll));
        }

        static constexpr TRotator Zero() noexcept
        {
            return TRotator(T{}, T{}, T{});
        }

        static constexpr std::uint8_t CompressAxisToByte(T angleDegrees) noexcept
        {
            return static_cast<std::uint8_t>(static_cast<std::uint32_t>((ClampAxis(angleDegrees) * T{ 256 } / T{ 360 }) + T{ 0.5 }) & 0xFFu);
        }

        static constexpr T DecompressAxisFromByte(std::uint8_t angleByte) noexcept
        {
            return static_cast<T>(angleByte) * T{ 360 } / T{ 256 };
        }

        static constexpr std::uint16_t CompressAxisToShort(T angleDegrees) noexcept
        {
            return static_cast<std::uint16_t>(static_cast<std::uint32_t>((ClampAxis(angleDegrees) * T{ 65536 } / T{ 360 }) + T{ 0.5 }) & 0xFFFFu);
        }

        static constexpr T DecompressAxisFromShort(std::uint16_t angleShort) noexcept
        {
            return static_cast<T>(angleShort) * T{ 360 } / T{ 65536 };
        }

    private:
        T m_Pitch = T{};
        T m_Yaw = T{};
        T m_Roll = T{};
    };

    using Rotator = TRotator<WorldReal>;
    using Rotatorf = TRotator<RenderReal>;
    using Rotatord = TRotator<double>;
}
