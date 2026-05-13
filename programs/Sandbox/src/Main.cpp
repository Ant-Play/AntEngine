#include <Ant/Core/Version.h>
#include <Ant/Math/Vector.h>

#include <iostream>

int main()
{
    const Ant::Math::Vector3 left(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 right(4.0f, 5.0f, 6.0f);

    std::cout << Ant::Core::GetEngineName() << " " << Ant::Core::GetEngineVersion() << '\n';
    std::cout << "Vector3 dot: " << left.Dot(right) << '\n';

    return 0;
}
