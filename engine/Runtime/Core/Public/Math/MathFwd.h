#pragma once

#include "Math/Bounds.h"
#include "Math/Geometry.h"
#include "Math/IntVector.h"
#include "Math/Matrix.h"
#include "Math/Quaternion.h"
#include "Math/RealTypes.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/Vector.h"

#include <cstdint>

namespace Ant::Math
{
    using FVector = Vector3;
    using FVector2D = Vector2;
    using FVector4 = Vector4;
    using FQuat = Quaternion;
    using FMatrix = Matrix4x4;
    using FPlane = Plane;
    using FTransform = Transform;
    using FSphere = Sphere;
    using FBox = Box;
    using FBox2D = Box2D;
    using FBoxSphereBounds = BoxSphereBounds;
    using FRotator = Rotator;
    using FRay = Ray;

    using FVector2f = Vector2f;
    using FVector2d = Vector2d;
    using FVector3f = Vector3f;
    using FVector3d = Vector3d;
    using FVector4f = Vector4f;
    using FVector4d = Vector4d;

    using FQuat4f = Quaternionf;
    using FQuat4d = Quaterniond;
    using FMatrix33f = Matrix3x3f;
    using FMatrix33d = Matrix3x3d;
    using FMatrix44f = Matrix4x4f;
    using FMatrix44d = Matrix4x4d;
    using FPlane4f = Planef;
    using FPlane4d = Planed;
    using FTransform3f = Transform3f;
    using FTransform3d = Transform3d;
    using FSphere3f = Spheref;
    using FSphere3d = Sphered;
    using FBox3f = Boxf;
    using FBox3d = Boxd;
    using FBox2f = Box2Df;
    using FBox2d = Box2Dd;
    using FBoxSphereBounds3f = BoxSphereBounds3f;
    using FBoxSphereBounds3d = BoxSphereBounds3d;
    using FCompactBoxSphereBounds3d = CompactBoxSphereBounds3d;
    using FRotator3f = Rotatorf;
    using FRotator3d = Rotatord;
    using FRay3f = Rayf;
    using FRay3d = Rayd;

    using FIntPoint = IntPoint;
    using FInt32Point = IntPoint;
    using FInt64Point = TIntPoint<std::int64_t>;
    using FUintPoint = TIntPoint<std::uint32_t>;
    using FUint32Point = TIntPoint<std::uint32_t>;
    using FUint64Point = TIntPoint<std::uint64_t>;

    using FIntRect = IntRect;
    using FInt32Rect = IntRect;
    using FInt64Rect = TIntRect<std::int64_t>;
    using FUintRect = TIntRect<std::uint32_t>;
    using FUint32Rect = TIntRect<std::uint32_t>;
    using FUint64Rect = TIntRect<std::uint64_t>;

    using FIntVector2 = IntVector2;
    using FIntVector3 = IntVector3;
    using FIntVector4 = IntVector4;
    using FIntVector = FIntVector3;
    using FInt32Vector2 = IntVector2;
    using FInt32Vector3 = IntVector3;
    using FInt32Vector4 = IntVector4;
    using FInt32Vector = FInt32Vector3;
    using FInt64Vector2 = TIntVector2<std::int64_t>;
    using FInt64Vector3 = TIntVector3<std::int64_t>;
    using FInt64Vector4 = TIntVector4<std::int64_t>;
    using FInt64Vector = FInt64Vector3;
    using FUintVector2 = TIntVector2<std::uint32_t>;
    using FUintVector3 = TIntVector3<std::uint32_t>;
    using FUintVector4 = TIntVector4<std::uint32_t>;
    using FUintVector = FUintVector3;
    using FUint32Vector2 = TIntVector2<std::uint32_t>;
    using FUint32Vector3 = TIntVector3<std::uint32_t>;
    using FUint32Vector4 = TIntVector4<std::uint32_t>;
    using FUint32Vector = FUint32Vector3;
    using FUint64Vector2 = TIntVector2<std::uint64_t>;
    using FUint64Vector3 = TIntVector3<std::uint64_t>;
    using FUint64Vector4 = TIntVector4<std::uint64_t>;
    using FUint64Vector = FUint64Vector3;
}
