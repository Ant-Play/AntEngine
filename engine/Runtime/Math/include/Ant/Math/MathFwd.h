#pragma once

#include <Ant/Math/DoubleMath.h>
#include <Ant/Math/Matrix.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Rotator.h>
#include <Ant/Math/Transform.h>
#include <Ant/Math/Vector.h>

namespace Ant::Math
{
    using Vector2f = Vector2;
    using Vector3f = Vector3;
    using Vector4f = Vector4;

    using Vector2d = DoubleVector2;
    using Vector3d = DoubleVector3;
    using Vector4d = DoubleVector4;

    using Matrix3x3f = Matrix3x3;
    using Matrix4x4f = Matrix4x4;
    using Matrix4x4d = DoubleMatrix4x4;

    using Quaternionf = Quaternion;
    using Rotatorf = Rotator;
    using Transform3f = Transform;
}
