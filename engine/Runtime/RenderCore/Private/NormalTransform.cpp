#include "NormalTransform.h"

#include "Math/Vector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace Ant::Render
{
    namespace
    {
        constexpr double SingularDeterminantThreshold = 1.0e-8;
        constexpr double MinimumIndependentSineSquared = 1.0e-12;

        bool IsFinite(const Ant::Math::Vector3& axis) noexcept
        {
            return std::isfinite(axis.X()) &&
                std::isfinite(axis.Y()) &&
                std::isfinite(axis.Z());
        }

        double MaxAbsComponent(const Ant::Math::Vector3& axis) noexcept
        {
            return std::max({
                std::abs(axis.X()),
                std::abs(axis.Y()),
                std::abs(axis.Z()),
            });
        }

        bool TryMakeUnitAxis(
            const Ant::Math::Vector3& axis,
            Ant::Math::Vector3& outUnitAxis) noexcept
        {
            const double scale = MaxAbsComponent(axis);
            if (scale == 0.0 || !std::isfinite(scale))
            {
                outUnitAxis = Ant::Math::Vector3::Zero();
                return false;
            }

            const Ant::Math::Vector3 scaledAxis = axis / scale;
            const double scaledLength = scaledAxis.Length();
            if (scaledLength == 0.0 || !std::isfinite(scaledLength))
            {
                outUnitAxis = Ant::Math::Vector3::Zero();
                return false;
            }
            outUnitAxis = scaledAxis / scaledLength;
            return IsFinite(outUnitAxis);
        }

        Ant::Math::Matrix4x4 MakeRotationMatrix(
            const Ant::Math::Vector3& xAxis,
            const Ant::Math::Vector3& yAxis,
            const Ant::Math::Vector3& zAxis) noexcept
        {
            return Ant::Math::Matrix4x4(
                xAxis.X(), xAxis.Y(), xAxis.Z(), 0.0,
                yAxis.X(), yAxis.Y(), yAxis.Z(), 0.0,
                zAxis.X(), zAxis.Y(), zAxis.Z(), 0.0,
                0.0, 0.0, 0.0, 1.0);
        }

        Ant::Math::Matrix4x4 BuildRotationFallback(
            const Ant::Math::Matrix4x4& localToWorld) noexcept
        {
            Ant::Math::Vector3 xAxis = localToWorld.GetScaledAxis(Ant::Math::MatrixAxis::X);
            Ant::Math::Vector3 yAxis = localToWorld.GetScaledAxis(Ant::Math::MatrixAxis::Y);
            Ant::Math::Vector3 zAxis = localToWorld.GetScaledAxis(Ant::Math::MatrixAxis::Z);
            if (!IsFinite(xAxis) || !IsFinite(yAxis) || !IsFinite(zAxis))
            {
                return Ant::Math::Matrix4x4::Identity();
            }

            Ant::Math::Vector3 unitX;
            Ant::Math::Vector3 unitY;
            Ant::Math::Vector3 unitZ;
            const bool bHasX = TryMakeUnitAxis(xAxis, unitX);
            const bool bHasY = TryMakeUnitAxis(yAxis, unitY);
            const bool bHasZ = TryMakeUnitAxis(zAxis, unitZ);

            const std::array<double, 3> pairScores = {
                bHasX && bHasY ? unitX.Cross(unitY).LengthSquared() : 0.0,
                bHasY && bHasZ ? unitY.Cross(unitZ).LengthSquared() : 0.0,
                bHasZ && bHasX ? unitZ.Cross(unitX).LengthSquared() : 0.0,
            };
            const auto strongestPair =
                std::max_element(pairScores.begin(), pairScores.end());
            if (*strongestPair > MinimumIndependentSineSquared)
            {
                switch (std::distance(pairScores.begin(), strongestPair))
                {
                case 0:
                    xAxis = unitX;
                    TryMakeUnitAxis(unitY - (xAxis * unitY.Dot(xAxis)), yAxis);
                    TryMakeUnitAxis(xAxis.Cross(yAxis), zAxis);
                    break;
                case 1:
                    yAxis = unitY;
                    TryMakeUnitAxis(unitZ - (yAxis * unitZ.Dot(yAxis)), zAxis);
                    TryMakeUnitAxis(yAxis.Cross(zAxis), xAxis);
                    break;
                case 2:
                default:
                    zAxis = unitZ;
                    TryMakeUnitAxis(unitX - (zAxis * unitX.Dot(zAxis)), xAxis);
                    TryMakeUnitAxis(zAxis.Cross(xAxis), yAxis);
                    break;
                }
                return MakeRotationMatrix(xAxis, yAxis, zAxis);
            }

            const std::array<double, 3> axisStrengths = {
                bHasX ? MaxAbsComponent(xAxis) : 0.0,
                bHasY ? MaxAbsComponent(yAxis) : 0.0,
                bHasZ ? MaxAbsComponent(zAxis) : 0.0,
            };
            const auto strongestAxis =
                std::max_element(axisStrengths.begin(), axisStrengths.end());
            if (*strongestAxis == 0.0)
            {
                return Ant::Math::Matrix4x4::Identity();
            }

            Ant::Math::Vector3 spareAxis;
            switch (std::distance(axisStrengths.begin(), strongestAxis))
            {
            case 0:
                xAxis = unitX;
                xAxis.FindBestAxisVectors(yAxis, spareAxis);
                yAxis = yAxis.Normalized();
                zAxis = xAxis.Cross(yAxis).Normalized();
                break;
            case 1:
                yAxis = unitY;
                yAxis.FindBestAxisVectors(xAxis, spareAxis);
                xAxis = xAxis.Normalized();
                zAxis = xAxis.Cross(yAxis).Normalized();
                break;
            case 2:
            default:
                zAxis = unitZ;
                zAxis.FindBestAxisVectors(xAxis, spareAxis);
                xAxis = xAxis.Normalized();
                yAxis = zAxis.Cross(xAxis).Normalized();
                break;
            }
            return MakeRotationMatrix(xAxis, yAxis, zAxis);
        }
    }

    NormalToWorldResult BuildNormalToWorld(const Ant::Math::Matrix4x4& localToWorld) noexcept
    {
        const double determinant = localToWorld.RotDeterminant();
        if (!localToWorld.ContainsNaN() &&
            std::isfinite(determinant) &&
            std::abs(determinant) >= SingularDeterminantThreshold)
        {
            return NormalToWorldResult{
                .m_NormalToWorld = localToWorld.Inverse().Transposed(),
                .m_bUsedSingularFallback = false,
            };
        }

        return NormalToWorldResult{
            .m_NormalToWorld = BuildRotationFallback(localToWorld),
            .m_bUsedSingularFallback = true,
        };
    }
}
