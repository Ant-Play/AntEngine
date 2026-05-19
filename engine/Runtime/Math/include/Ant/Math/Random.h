#pragma once

#include <Ant/Math/Geometry.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Vector.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace Ant::Math
{
    class RandomStream
    {
    public:
        constexpr RandomStream() noexcept
        {
            Seed(0);
        }

        explicit constexpr RandomStream(std::uint64_t seed) noexcept
        {
            Seed(seed);
        }

        constexpr void Seed(std::uint64_t seed) noexcept
        {
            m_Seed = seed;
            m_State = seed + Increment;
            NextUInt();
        }

        constexpr void Initialize(std::uint64_t seed) noexcept
        {
            Seed(seed);
        }

        constexpr void Reset() noexcept
        {
            const std::uint64_t seed = m_Seed;
            Seed(seed);
        }

        constexpr void GenerateNewSeed() noexcept
        {
            const std::uint64_t seed = NextUInt64();
            Seed(seed);
        }

        constexpr std::uint64_t InitialSeed() const noexcept
        {
            return m_Seed;
        }

        constexpr std::uint64_t GetInitialSeed() const noexcept
        {
            return InitialSeed();
        }

        constexpr std::uint64_t State() const noexcept
        {
            return m_State;
        }

        constexpr std::uint64_t GetCurrentSeed() const noexcept
        {
            return State();
        }

        constexpr std::uint32_t NextUInt() noexcept
        {
            const std::uint64_t oldState = m_State;
            m_State = (oldState * Multiplier) + Increment;

            const std::uint32_t xorshifted = static_cast<std::uint32_t>(((oldState >> 18u) ^ oldState) >> 27u);
            const std::uint32_t rotation = static_cast<std::uint32_t>(oldState >> 59u);
            return (xorshifted >> rotation) | (xorshifted << ((0u - rotation) & 31u));
        }

        constexpr std::uint64_t NextUInt64() noexcept
        {
            return (static_cast<std::uint64_t>(NextUInt()) << 32u) | static_cast<std::uint64_t>(NextUInt());
        }

        constexpr float NextFloat() noexcept
        {
            return static_cast<float>(NextUInt() >> 8u) * (1.0f / 16777216.0f);
        }

        constexpr float NextSignedFloat() noexcept
        {
            return (NextFloat() * 2.0f) - 1.0f;
        }

        constexpr int RangeInt(int minInclusive, int maxInclusive) noexcept
        {
            if (maxInclusive < minInclusive)
            {
                const int temp = minInclusive;
                minInclusive = maxInclusive;
                maxInclusive = temp;
            }

            if (minInclusive == maxInclusive)
            {
                return minInclusive;
            }

            const std::uint64_t span = static_cast<std::uint64_t>(static_cast<std::int64_t>(maxInclusive) - static_cast<std::int64_t>(minInclusive)) + 1u;
            if (span >= (std::uint64_t{ 1 } << 32u))
            {
                return static_cast<int>(NextUInt());
            }

            const std::uint64_t range = std::uint64_t{ 1 } << 32u;
            const std::uint64_t limit = range - (range % span);
            std::uint32_t value = NextUInt();
            while (static_cast<std::uint64_t>(value) >= limit)
            {
                value = NextUInt();
            }

            return static_cast<int>(static_cast<std::int64_t>(minInclusive) + static_cast<std::int64_t>(static_cast<std::uint64_t>(value) % span));
        }

        constexpr float RangeFloat(float minInclusive, float maxExclusive) noexcept
        {
            if (maxExclusive < minInclusive)
            {
                const float temp = minInclusive;
                minInclusive = maxExclusive;
                maxExclusive = temp;
            }

            if (minInclusive == maxExclusive)
            {
                return minInclusive;
            }

            return Ant::Math::Lerp(minInclusive, maxExclusive, NextFloat());
        }

        constexpr bool Chance(float probability) noexcept
        {
            return NextFloat() < Clamp(probability, 0.0f, 1.0f);
        }

        constexpr std::uint32_t GetUnsignedInt() noexcept
        {
            return NextUInt();
        }

        constexpr float GetFraction() noexcept
        {
            return NextFloat();
        }

        constexpr float FRand() noexcept
        {
            return NextFloat();
        }

        constexpr int RandHelper(int maxExclusive) noexcept
        {
            return maxExclusive > 0 ? RangeInt(0, maxExclusive - 1) : 0;
        }

        constexpr std::uint64_t RandHelper64(std::uint64_t maxExclusive) noexcept
        {
            return maxExclusive > 0ull ? (NextUInt64() % maxExclusive) : 0ull;
        }

        constexpr int RandRange(int minInclusive, int maxInclusive) noexcept
        {
            return RangeInt(minInclusive, maxInclusive);
        }

        constexpr float RandRange(float minInclusive, float maxExclusive) noexcept
        {
            return RangeFloat(minInclusive, maxExclusive);
        }

        constexpr double RandRange(double minInclusive, double maxExclusive) noexcept
        {
            if (maxExclusive < minInclusive)
            {
                const double temp = minInclusive;
                minInclusive = maxExclusive;
                maxExclusive = temp;
            }

            if (minInclusive == maxExclusive)
            {
                return minInclusive;
            }

            return minInclusive + ((maxExclusive - minInclusive) * static_cast<double>(NextFloat()));
        }

        constexpr float FRandRange(float minInclusive, float maxExclusive) noexcept
        {
            return RangeFloat(minInclusive, maxExclusive);
        }

        constexpr double FRandRange(double minInclusive, double maxExclusive) noexcept
        {
            return RandRange(minInclusive, maxExclusive);
        }

        constexpr bool RandBool() noexcept
        {
            return RandRange(0, 1) == 1;
        }

        template <SupportedReal T = WorldReal>
        TVector3<T> GetUnitVector() noexcept
        {
            TVector3<T> result;
            T lengthSquared = T{};
            do
            {
                result = TVector3<T>(
                    static_cast<T>(NextSignedFloat()),
                    static_cast<T>(NextSignedFloat()),
                    static_cast<T>(NextSignedFloat()));
                lengthSquared = result.LengthSquared();
            }
            while (lengthSquared > T{ 1 } || lengthSquared <= RealTraits<T>::SmallNumber);

            return result.Normalized();
        }

        template <SupportedReal T = WorldReal>
        TVector3<T> VRand() noexcept
        {
            return GetUnitVector<T>();
        }

        template <SupportedReal T, typename AngleT>
            requires std::is_arithmetic_v<AngleT>
        TVector3<T> VRandCone(const TVector3<T>& direction, AngleT coneHalfAngleRad) noexcept
        {
            const TVector3<T> axis = direction.Normalized();
            const T coneHalfAngle = static_cast<T>(coneHalfAngleRad);
            if (coneHalfAngle <= T{} || axis.IsNearlyZero())
            {
                return axis;
            }

            const T theta = static_cast<T>(TwoPi) * static_cast<T>(FRand());
            T phi = static_cast<T>(std::acos((T{ 2 } * static_cast<T>(FRand())) - T{ 1 }));
            phi = static_cast<T>(std::fmod(phi, coneHalfAngle));
            return ConeVector(axis, theta, phi);
        }

        template <SupportedReal T, typename AngleT1, typename AngleT2>
            requires(std::is_arithmetic_v<AngleT1> && std::is_arithmetic_v<AngleT2>)
        TVector3<T> VRandCone(const TVector3<T>& direction, AngleT1 horizontalConeHalfAngleRad, AngleT2 verticalConeHalfAngleRad) noexcept
        {
            const TVector3<T> axis = direction.Normalized();
            const T horizontalConeHalfAngle = static_cast<T>(horizontalConeHalfAngleRad);
            const T verticalConeHalfAngle = static_cast<T>(verticalConeHalfAngleRad);
            if (horizontalConeHalfAngle <= T{} || verticalConeHalfAngle <= T{} || axis.IsNearlyZero())
            {
                return axis;
            }

            const T theta = static_cast<T>(TwoPi) * static_cast<T>(FRand());
            T phi = static_cast<T>(std::acos((T{ 2 } * static_cast<T>(FRand())) - T{ 1 }));

            T coneHalfAngleRad =
                ((static_cast<T>(std::cos(theta)) / verticalConeHalfAngle) * (static_cast<T>(std::cos(theta)) / verticalConeHalfAngle))
                + ((static_cast<T>(std::sin(theta)) / horizontalConeHalfAngle) * (static_cast<T>(std::sin(theta)) / horizontalConeHalfAngle));
            coneHalfAngleRad = static_cast<T>(std::sqrt(T{ 1 } / coneHalfAngleRad));
            phi = static_cast<T>(std::fmod(phi, coneHalfAngleRad));
            return ConeVector(axis, theta, phi);
        }

        template <SupportedReal T = WorldReal>
        TVector2<T> RandPointInCircle(T radius) noexcept
        {
            TVector2<T> point;
            T lengthSquared = T{};
            do
            {
                point = TVector2<T>(
                    static_cast<T>(NextSignedFloat()),
                    static_cast<T>(NextSignedFloat()));
                lengthSquared = point.LengthSquared();
            }
            while (lengthSquared > T{ 1 });

            return point * radius;
        }

        template <SupportedReal T>
        TVector3<T> RandPointInBox(const TBox<T>& box) noexcept
        {
            return TVector3<T>(
                FRandRange(box.Min().X(), box.Max().X()),
                FRandRange(box.Min().Y(), box.Max().Y()),
                FRandRange(box.Min().Z(), box.Max().Z()));
        }

    private:
        static constexpr std::uint64_t Multiplier = 6364136223846793005ull;
        static constexpr std::uint64_t Increment = 1442695040888963407ull;

        template <SupportedReal T>
        static TVector3<T> ConeVector(const TVector3<T>& axis, T theta, T phi) noexcept
        {
            const TVector3<T> reference = Ant::Math::Abs(axis.Z()) < T{ 0.999 }
                ? TVector3<T>(T{}, T{}, T{ 1 })
                : TVector3<T>(T{}, T{ 1 }, T{});
            const TVector3<T> basisX = reference.Cross(axis).Normalized();
            const TVector3<T> basisY = axis.Cross(basisX).Normalized();
            const T sinPhi = static_cast<T>(std::sin(phi));
            const T cosPhi = static_cast<T>(std::cos(phi));
            const T sinTheta = static_cast<T>(std::sin(theta));
            const T cosTheta = static_cast<T>(std::cos(theta));
            return ((axis * cosPhi) + (basisX * (cosTheta * sinPhi)) + (basisY * (sinTheta * sinPhi))).Normalized();
        }

        std::uint64_t m_Seed = 0;
        std::uint64_t m_State = Increment;
    };

    inline RandomStream& GlobalRandomStream() noexcept
    {
        static thread_local RandomStream stream(0x9e3779b97f4a7c15ull);
        return stream;
    }

    inline int Rand() noexcept
    {
        return static_cast<int>(GlobalRandomStream().GetUnsignedInt() & 0x7fffffffu);
    }

    inline float FRand() noexcept
    {
        return GlobalRandomStream().FRand();
    }

    inline int RandHelper(int maxExclusive) noexcept
    {
        return GlobalRandomStream().RandHelper(maxExclusive);
    }

    inline std::uint64_t RandHelper64(std::uint64_t maxExclusive) noexcept
    {
        return GlobalRandomStream().RandHelper64(maxExclusive);
    }

    inline int RandRange(int minInclusive, int maxInclusive) noexcept
    {
        return GlobalRandomStream().RandRange(minInclusive, maxInclusive);
    }

    inline float RandRange(float minInclusive, float maxExclusive) noexcept
    {
        return GlobalRandomStream().RandRange(minInclusive, maxExclusive);
    }

    inline double RandRange(double minInclusive, double maxExclusive) noexcept
    {
        return GlobalRandomStream().RandRange(minInclusive, maxExclusive);
    }

    inline float FRandRange(float minInclusive, float maxExclusive) noexcept
    {
        return GlobalRandomStream().FRandRange(minInclusive, maxExclusive);
    }

    inline double FRandRange(double minInclusive, double maxExclusive) noexcept
    {
        return GlobalRandomStream().FRandRange(minInclusive, maxExclusive);
    }

    inline bool RandBool() noexcept
    {
        return GlobalRandomStream().RandBool();
    }

    template <SupportedReal T = WorldReal>
    inline TVector3<T> VRand() noexcept
    {
        return GlobalRandomStream().VRand<T>();
    }

    template <SupportedReal T, typename AngleT>
        requires std::is_arithmetic_v<AngleT>
    inline TVector3<T> VRandCone(const TVector3<T>& direction, AngleT coneHalfAngleRad) noexcept
    {
        return GlobalRandomStream().VRandCone(direction, coneHalfAngleRad);
    }

    template <SupportedReal T, typename AngleT1, typename AngleT2>
        requires(std::is_arithmetic_v<AngleT1> && std::is_arithmetic_v<AngleT2>)
    inline TVector3<T> VRandCone(const TVector3<T>& direction, AngleT1 horizontalConeHalfAngleRad, AngleT2 verticalConeHalfAngleRad) noexcept
    {
        return GlobalRandomStream().VRandCone(direction, horizontalConeHalfAngleRad, verticalConeHalfAngleRad);
    }

    template <SupportedReal T = WorldReal>
    inline TVector2<T> RandPointInCircle(T radius) noexcept
    {
        return GlobalRandomStream().RandPointInCircle(radius);
    }

    template <SupportedReal T>
    inline TVector3<T> RandPointInBox(const TBox<T>& box) noexcept
    {
        return GlobalRandomStream().RandPointInBox(box);
    }
}
