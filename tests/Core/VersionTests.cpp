#include <Ant/Core/Version.h>

#include "TestSupport/TestMacros.h"

#include <string_view>

int main()
{
    ANT_TEST_EXPECT_EQ(Ant::Core::GetEngineName(), std::string_view("AntEngine"));
    ANT_TEST_EXPECT_EQ(Ant::Core::GetEngineVersion(), std::string_view("0.1.0"));
    return 0;
}
