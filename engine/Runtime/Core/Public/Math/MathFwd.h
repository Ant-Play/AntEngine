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

namespace Ant::Math
{
    using Vector = Vector3;
    using Vector2D = Vector2;
    using Quat = Quaternion;
    using Matrix = Matrix4x4;
    using Transform3D = Transform;
    using Sphere3D = Sphere;
    using Box3D = Box;
    using Box2 = Box2D;
    using BoxSphere = BoxSphereBounds;
    using Rotator3D = Rotator;
    using Ray3D = Ray;

    using Quat4f = Quaternionf;
    using Quat4d = Quaterniond;
    using Matrix33f = Matrix3x3f;
    using Matrix33d = Matrix3x3d;
    using Matrix44f = Matrix4x4f;
    using Matrix44d = Matrix4x4d;
    using Plane4f = Planef;
    using Plane4d = Planed;
    using Sphere3f = Spheref;
    using Sphere3d = Sphered;
    using Box3f = Boxf;
    using Box3d = Boxd;
    using Box2f = Box2Df;
    using Box2d = Box2Dd;
    using Rotator3f = Rotatorf;
    using Rotator3d = Rotatord;
    using Ray3f = Rayf;
    using Ray3d = Rayd;
}
