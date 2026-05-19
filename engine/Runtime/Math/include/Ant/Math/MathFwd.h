#pragma once

#include <Ant/Math/Bounds.h>
#include <Ant/Math/Geometry.h>
#include <Ant/Math/Matrix.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Rotator.h>
#include <Ant/Math/Transform.h>
#include <Ant/Math/Vector.h>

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
}
