#include <Ant/Math/Vector.h>

#include "TestSupport/TestMacros.h"

int main()
{
    const Ant::Math::Vector2 a2(1.0f, 2.0f);
    const Ant::Math::Vector2 b2(3.0f, 4.0f);
    const Ant::Math::Vector2 sum2 = a2 + b2;
    ANT_TEST_EXPECT_NEAR(sum2.X(), 4.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum2.Y(), 6.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(a2.Dot(b2), 11.0f, 0.0001f);

    const Ant::Math::Vector3 a3(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 b3(4.0f, 5.0f, 6.0f);
    const Ant::Math::Vector3 sum3 = a3 + b3;
    ANT_TEST_EXPECT_NEAR(sum3.X(), 5.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum3.Y(), 7.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum3.Z(), 9.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(a3.Dot(b3), 32.0f, 0.0001f);

    const Ant::Math::Vector4 a4(1.0f, 2.0f, 3.0f, 4.0f);
    const Ant::Math::Vector4 b4(5.0f, 6.0f, 7.0f, 8.0f);
    const Ant::Math::Vector4 sum4 = a4 + b4;
    ANT_TEST_EXPECT_NEAR(sum4.X(), 6.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum4.Y(), 8.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum4.Z(), 10.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum4.W(), 12.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(a4.Dot(b4), 70.0f, 0.0001f);

    return 0;
}
