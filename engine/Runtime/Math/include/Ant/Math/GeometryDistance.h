#pragma once

#include <Ant/Math/AdvancedGeometry.h>
#include <Ant/Math/GeometryQueries.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <cmath>
#include <limits>

namespace Ant::Math
{
    namespace Detail
    {
        template <SupportedReal T>
        constexpr T ClampUnit(T value) noexcept
        {
            return Ant::Math::Clamp(value, T{ 0 }, T{ 1 });
        }

        template <SupportedReal T>
        struct TSegmentSegmentClosest
        {
            T DistanceSquared = T{ 0 };
            T ParameterA = T{ 0 };
            T ParameterB = T{ 0 };
            TVector3<T> ClosestA = TVector3<T>::Zero();
            TVector3<T> ClosestB = TVector3<T>::Zero();
        };

        template <SupportedReal T>
        inline TSegmentSegmentClosest<T> ClosestSegmentSegment(
            const TLineSegment<T>& a,
            const TLineSegment<T>& b) noexcept
        {
            const TVector3<T> d1 = a.End() - a.Start();
            const TVector3<T> d2 = b.End() - b.Start();
            const TVector3<T> r = a.Start() - b.Start();
            const T lengthA = d1.Dot(d1);
            const T lengthB = d2.Dot(d2);
            const T d2r = d2.Dot(r);
            T s = T{ 0 };
            T t = T{ 0 };

            if (Ant::Math::IsNearlyZero(lengthA, RealTraits<T>::SmallNumber)
                && Ant::Math::IsNearlyZero(lengthB, RealTraits<T>::SmallNumber))
            {
                const TVector3<T> diff = a.Start() - b.Start();
                return TSegmentSegmentClosest<T>{ diff.LengthSquared(), T{ 0 }, T{ 0 }, a.Start(), b.Start() };
            }

            if (Ant::Math::IsNearlyZero(lengthA, RealTraits<T>::SmallNumber))
            {
                t = ClampUnit(d2r / lengthB);
            }
            else
            {
                const T d1r = d1.Dot(r);
                if (Ant::Math::IsNearlyZero(lengthB, RealTraits<T>::SmallNumber))
                {
                    s = ClampUnit(-d1r / lengthA);
                }
                else
                {
                    const T d1d2 = d1.Dot(d2);
                    const T denominator = (lengthA * lengthB) - (d1d2 * d1d2);
                    if (!Ant::Math::IsNearlyZero(denominator, RealTraits<T>::SmallNumber))
                    {
                        s = ClampUnit(((d1d2 * d2r) - (d1r * lengthB)) / denominator);
                    }

                    t = ((d1d2 * s) + d2r) / lengthB;
                    if (t < T{ 0 })
                    {
                        t = T{ 0 };
                        s = ClampUnit(-d1r / lengthA);
                    }
                    else if (t > T{ 1 })
                    {
                        t = T{ 1 };
                        s = ClampUnit((d1d2 - d1r) / lengthA);
                    }
                }
            }

            const TVector3<T> closestA = a.Start() + (d1 * s);
            const TVector3<T> closestB = b.Start() + (d2 * t);
            return TSegmentSegmentClosest<T>{
                (closestA - closestB).LengthSquared(),
                s,
                t,
                closestA,
                closestB,
            };
        }
    }

    template <SupportedReal T>
    class TDistPoint3Triangle3
    {
    public:
        using FReal = T;
        using VectorType = TVector3<T>;
        using TriangleType = TTriangle<T>;

        VectorType ClosestTrianglePoint = VectorType::Zero();
        VectorType Barycentric = VectorType::Zero();

        TDistPoint3Triangle3(const VectorType& point, const TriangleType& triangle) noexcept
            : m_Point(point)
            , m_Triangle(triangle)
        {
            Compute();
        }

        T Get() const noexcept
        {
            return static_cast<T>(std::sqrt(m_DistanceSquared));
        }

        constexpr T GetSquared() const noexcept
        {
            return m_DistanceSquared;
        }

    private:
        void SetResult(const VectorType& closestPoint, const VectorType& barycentric) noexcept
        {
            ClosestTrianglePoint = closestPoint;
            Barycentric = barycentric;
            m_DistanceSquared = (m_Point - closestPoint).LengthSquared();
        }

        void Compute() noexcept
        {
            const VectorType& a = m_Triangle.A();
            const VectorType& b = m_Triangle.B();
            const VectorType& c = m_Triangle.C();
            const VectorType ab = b - a;
            const VectorType ac = c - a;
            const VectorType ap = m_Point - a;
            const T d1 = ab.Dot(ap);
            const T d2 = ac.Dot(ap);
            if (d1 <= T{ 0 } && d2 <= T{ 0 })
            {
                SetResult(a, VectorType(T{ 1 }, T{ 0 }, T{ 0 }));
                return;
            }

            const VectorType bp = m_Point - b;
            const T d3 = ab.Dot(bp);
            const T d4 = ac.Dot(bp);
            if (d3 >= T{ 0 } && d4 <= d3)
            {
                SetResult(b, VectorType(T{ 0 }, T{ 1 }, T{ 0 }));
                return;
            }

            const T vc = (d1 * d4) - (d3 * d2);
            if (vc <= T{ 0 } && d1 >= T{ 0 } && d3 <= T{ 0 })
            {
                const T v = d1 / (d1 - d3);
                SetResult(a + (ab * v), VectorType(T{ 1 } - v, v, T{ 0 }));
                return;
            }

            const VectorType cp = m_Point - c;
            const T d5 = ab.Dot(cp);
            const T d6 = ac.Dot(cp);
            if (d6 >= T{ 0 } && d5 <= d6)
            {
                SetResult(c, VectorType(T{ 0 }, T{ 0 }, T{ 1 }));
                return;
            }

            const T vb = (d5 * d2) - (d1 * d6);
            if (vb <= T{ 0 } && d2 >= T{ 0 } && d6 <= T{ 0 })
            {
                const T w = d2 / (d2 - d6);
                SetResult(a + (ac * w), VectorType(T{ 1 } - w, T{ 0 }, w));
                return;
            }

            const T va = (d3 * d6) - (d5 * d4);
            if (va <= T{ 0 } && (d4 - d3) >= T{ 0 } && (d5 - d6) >= T{ 0 })
            {
                const T w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
                SetResult(b + ((c - b) * w), VectorType(T{ 0 }, T{ 1 } - w, w));
                return;
            }

            const T denominator = T{ 1 } / (va + vb + vc);
            const T v = vb * denominator;
            const T w = vc * denominator;
            SetResult(a + (ab * v) + (ac * w), VectorType(T{ 1 } - v - w, v, w));
        }

        VectorType m_Point = VectorType::Zero();
        TriangleType m_Triangle;
        T m_DistanceSquared = T{ 0 };
    };

    template <SupportedReal T>
    class TDistSegment3Triangle3
    {
    public:
        using FReal = T;
        using VectorType = TVector3<T>;
        using SegmentType = TLineSegment<T>;
        using TriangleType = TTriangle<T>;

        VectorType ClosestSegmentPoint = VectorType::Zero();
        VectorType ClosestTrianglePoint = VectorType::Zero();
        VectorType TriangleBarycentric = VectorType::Zero();
        T SegmentParameter = T{ 0 };

        TDistSegment3Triangle3(const SegmentType& segment, const TriangleType& triangle) noexcept
            : m_Segment(segment)
            , m_Triangle(triangle)
        {
            Compute();
        }

        T Get() const noexcept
        {
            return static_cast<T>(std::sqrt(m_DistanceSquared));
        }

        constexpr T GetSquared() const noexcept
        {
            return m_DistanceSquared;
        }

    private:
        void Consider(const VectorType& segmentPoint, const VectorType& trianglePoint, const VectorType& barycentric, T segmentParameter) noexcept
        {
            const T distanceSquared = (segmentPoint - trianglePoint).LengthSquared();
            if (distanceSquared < m_DistanceSquared)
            {
                m_DistanceSquared = distanceSquared;
                ClosestSegmentPoint = segmentPoint;
                ClosestTrianglePoint = trianglePoint;
                TriangleBarycentric = barycentric;
                SegmentParameter = segmentParameter;
            }
        }

        void Compute() noexcept
        {
            m_DistanceSquared = std::numeric_limits<T>::max();

            VectorType intersection;
            VectorType normal;
            if (SegmentTriangleIntersection(
                    m_Segment.Start(),
                    m_Segment.End(),
                    m_Triangle.A(),
                    m_Triangle.B(),
                    m_Triangle.C(),
                    intersection,
                    normal))
            {
                const VectorType delta = m_Segment.End() - m_Segment.Start();
                const T lengthSquared = delta.LengthSquared();
                const T parameter = Ant::Math::IsNearlyZero(lengthSquared, RealTraits<T>::SmallNumber)
                    ? T{ 0 }
                    : Detail::ClampUnit((intersection - m_Segment.Start()).Dot(delta) / lengthSquared);
                const TDistPoint3Triangle3<T> pointQuery(intersection, m_Triangle);
                Consider(intersection, pointQuery.ClosestTrianglePoint, pointQuery.Barycentric, parameter);
                return;
            }

            const TDistPoint3Triangle3<T> startQuery(m_Segment.Start(), m_Triangle);
            Consider(m_Segment.Start(), startQuery.ClosestTrianglePoint, startQuery.Barycentric, T{ 0 });

            const TDistPoint3Triangle3<T> endQuery(m_Segment.End(), m_Triangle);
            Consider(m_Segment.End(), endQuery.ClosestTrianglePoint, endQuery.Barycentric, T{ 1 });

            const SegmentType edges[3] = {
                SegmentType(m_Triangle.A(), m_Triangle.B()),
                SegmentType(m_Triangle.B(), m_Triangle.C()),
                SegmentType(m_Triangle.C(), m_Triangle.A()),
            };

            for (int edgeIndex = 0; edgeIndex < 3; ++edgeIndex)
            {
                const auto closest = Detail::ClosestSegmentSegment(m_Segment, edges[edgeIndex]);
                VectorType barycentric;
                if (edgeIndex == 0)
                {
                    barycentric = VectorType(T{ 1 } - closest.ParameterB, closest.ParameterB, T{ 0 });
                }
                else if (edgeIndex == 1)
                {
                    barycentric = VectorType(T{ 0 }, T{ 1 } - closest.ParameterB, closest.ParameterB);
                }
                else
                {
                    barycentric = VectorType(closest.ParameterB, T{ 0 }, T{ 1 } - closest.ParameterB);
                }

                Consider(closest.ClosestA, closest.ClosestB, barycentric, closest.ParameterA);
            }
        }

        SegmentType m_Segment;
        TriangleType m_Triangle;
        T m_DistanceSquared = T{ 0 };
    };

    template <SupportedReal T>
    class TDistTriangle3Triangle3
    {
    public:
        using FReal = T;
        using VectorType = TVector3<T>;
        using TriangleType = TTriangle<T>;
        using SegmentType = TLineSegment<T>;

        VectorType ClosestPointA = VectorType::Zero();
        VectorType ClosestPointB = VectorType::Zero();

        TDistTriangle3Triangle3(const TriangleType& a, const TriangleType& b) noexcept
            : m_A(a)
            , m_B(b)
        {
            Compute();
        }

        T Get() const noexcept
        {
            return static_cast<T>(std::sqrt(m_DistanceSquared));
        }

        constexpr T GetSquared() const noexcept
        {
            return m_DistanceSquared;
        }

    private:
        void Consider(const VectorType& pointA, const VectorType& pointB) noexcept
        {
            const T distanceSquared = (pointA - pointB).LengthSquared();
            if (distanceSquared < m_DistanceSquared)
            {
                m_DistanceSquared = distanceSquared;
                ClosestPointA = pointA;
                ClosestPointB = pointB;
            }
        }

        void Compute() noexcept
        {
            m_DistanceSquared = std::numeric_limits<T>::max();

            const SegmentType edgesA[3] = {
                SegmentType(m_A.A(), m_A.B()),
                SegmentType(m_A.B(), m_A.C()),
                SegmentType(m_A.C(), m_A.A()),
            };
            const SegmentType edgesB[3] = {
                SegmentType(m_B.A(), m_B.B()),
                SegmentType(m_B.B(), m_B.C()),
                SegmentType(m_B.C(), m_B.A()),
            };

            for (const SegmentType& edge : edgesA)
            {
                const TDistSegment3Triangle3<T> query(edge, m_B);
                Consider(query.ClosestSegmentPoint, query.ClosestTrianglePoint);
            }

            for (const SegmentType& edge : edgesB)
            {
                const TDistSegment3Triangle3<T> query(edge, m_A);
                Consider(query.ClosestTrianglePoint, query.ClosestSegmentPoint);
            }
        }

        TriangleType m_A;
        TriangleType m_B;
        T m_DistanceSquared = T{ 0 };
    };

    using DistPoint3Triangle3 = TDistPoint3Triangle3<WorldReal>;
    using DistPoint3Triangle3f = TDistPoint3Triangle3<RenderReal>;
    using DistPoint3Triangle3d = TDistPoint3Triangle3<double>;

    using DistSegment3Triangle3 = TDistSegment3Triangle3<WorldReal>;
    using DistSegment3Triangle3f = TDistSegment3Triangle3<RenderReal>;
    using DistSegment3Triangle3d = TDistSegment3Triangle3<double>;

    using DistTriangle3Triangle3 = TDistTriangle3Triangle3<WorldReal>;
    using DistTriangle3Triangle3f = TDistTriangle3Triangle3<RenderReal>;
    using DistTriangle3Triangle3d = TDistTriangle3Triangle3<double>;
}
