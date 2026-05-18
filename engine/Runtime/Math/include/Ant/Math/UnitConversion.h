#pragma once

#include <Ant/Math/MathCommon.h>

namespace Ant::Math
{
    inline constexpr float CentimetersPerMeter = 100.0f;
    inline constexpr float MillimetersPerMeter = 1000.0f;
    inline constexpr float MetersPerKilometer = 1000.0f;
    inline constexpr float CentimetersPerInch = 2.54f;
    inline constexpr float InchesPerFoot = 12.0f;
    inline constexpr float FeetPerYard = 3.0f;
    inline constexpr float FeetPerMile = 5280.0f;

    enum class DistanceUnit
    {
        Millimeters,
        Centimeters,
        Meters,
        Kilometers,
        Inches,
        Feet,
        Yards,
        Miles
    };

    enum class AngleUnit
    {
        Degrees,
        Radians,
        Revolutions
    };

    enum class TimeUnit
    {
        Milliseconds,
        Seconds,
        Minutes,
        Hours
    };

    constexpr float MetersToCentimeters(float meters) noexcept
    {
        return meters * CentimetersPerMeter;
    }

    constexpr float CentimetersToMeters(float centimeters) noexcept
    {
        return centimeters / CentimetersPerMeter;
    }

    constexpr float KilometersToMeters(float kilometers) noexcept
    {
        return kilometers * MetersPerKilometer;
    }

    constexpr float MetersToKilometers(float meters) noexcept
    {
        return meters / MetersPerKilometer;
    }

    constexpr float InchesToCentimeters(float inches) noexcept
    {
        return inches * CentimetersPerInch;
    }

    constexpr float CentimetersToInches(float centimeters) noexcept
    {
        return centimeters / CentimetersPerInch;
    }

    constexpr float DistanceUnitToMeters(DistanceUnit unit) noexcept
    {
        switch (unit)
        {
        case DistanceUnit::Millimeters:
            return 1.0f / MillimetersPerMeter;
        case DistanceUnit::Centimeters:
            return 1.0f / CentimetersPerMeter;
        case DistanceUnit::Meters:
            return 1.0f;
        case DistanceUnit::Kilometers:
            return MetersPerKilometer;
        case DistanceUnit::Inches:
            return CentimetersToMeters(CentimetersPerInch);
        case DistanceUnit::Feet:
            return CentimetersToMeters(CentimetersPerInch * InchesPerFoot);
        case DistanceUnit::Yards:
            return CentimetersToMeters(CentimetersPerInch * InchesPerFoot * FeetPerYard);
        case DistanceUnit::Miles:
            return CentimetersToMeters(CentimetersPerInch * InchesPerFoot * FeetPerMile);
        }

        return 1.0f;
    }

    constexpr float ConvertDistance(float value, DistanceUnit from, DistanceUnit to) noexcept
    {
        return value * DistanceUnitToMeters(from) / DistanceUnitToMeters(to);
    }

    constexpr float AngleUnitToRadians(AngleUnit unit) noexcept
    {
        switch (unit)
        {
        case AngleUnit::Degrees:
            return DegreesToRadians;
        case AngleUnit::Radians:
            return 1.0f;
        case AngleUnit::Revolutions:
            return TwoPi;
        }

        return 1.0f;
    }

    constexpr float ConvertAngle(float value, AngleUnit from, AngleUnit to) noexcept
    {
        return value * AngleUnitToRadians(from) / AngleUnitToRadians(to);
    }

    constexpr float TimeUnitToSeconds(TimeUnit unit) noexcept
    {
        switch (unit)
        {
        case TimeUnit::Milliseconds:
            return 0.001f;
        case TimeUnit::Seconds:
            return 1.0f;
        case TimeUnit::Minutes:
            return 60.0f;
        case TimeUnit::Hours:
            return 3600.0f;
        }

        return 1.0f;
    }

    constexpr float ConvertTime(float value, TimeUnit from, TimeUnit to) noexcept
    {
        return value * TimeUnitToSeconds(from) / TimeUnitToSeconds(to);
    }
}
