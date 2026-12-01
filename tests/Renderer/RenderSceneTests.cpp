#include "RenderScene.h"

#include <catch_amalgamated.hpp>

TEST_CASE("Primitive identity belongs to its scene across reset and move", "[Renderer][Visibility]")
{
    using namespace Ant::Render;
    const RenderPrimitiveKey key{{1,1},{1,1}};
    RenderScene first, second;
    const auto a=first.AddPrimitive(key).m_Id;
    const auto b=second.AddPrimitive(key).m_Id;
    CHECK(first.FindPrimitive(b)==nullptr);
    CHECK(second.FindPrimitive(a)==nullptr);
    second=std::move(first);
    CHECK(second.FindPrimitive(a)!=nullptr);
    CHECK(second.FindPrimitive(b)==nullptr);
    const auto fresh=first.AddPrimitive(key).m_Id;
    CHECK(second.FindPrimitive(fresh)==nullptr);
    second.Reset();
    (void)second.AddPrimitive(key);
    CHECK(second.FindPrimitive(a)==nullptr);
}

TEST_CASE("RenderScene allocates stable primitive ids and reuses slots with new generations", "[Renderer]")
{
    Ant::Render::RenderScene scene;
    const Ant::Render::RenderPrimitiveKey key{
        .m_Actor = Ant::Scene::ActorHandle(1, 1),
        .m_Component = Ant::Scene::ComponentHandle(2, 1),
    };

    Ant::Render::RenderPrimitive& primitive = scene.AddPrimitive(key);

    CHECK(scene.GetPrimitiveCount() == 1);
    CHECK(primitive.m_Key == key);
    CHECK(primitive.m_Id.m_Index == 0);
    CHECK(primitive.m_Id.m_Generation == 1);
    CHECK(Ant::Render::HasDirtyFlag(primitive.m_DirtyFlags, Ant::Render::RenderPrimitiveDirtyFlags::Added));
    CHECK(scene.FindPrimitive(key) == &primitive);
    CHECK(scene.FindPrimitive(primitive.m_Id) == &primitive);

    const Ant::Render::RenderPrimitiveId removedId = primitive.m_Id;
    REQUIRE(scene.RemovePrimitive(key));

    CHECK(scene.GetPrimitiveCount() == 0);
    CHECK(scene.FindPrimitive(key) == nullptr);
    CHECK(scene.FindPrimitive(removedId) == nullptr);

    Ant::Render::RenderPrimitive& replacement = scene.AddPrimitive(key);

    CHECK(scene.GetPrimitiveCount() == 1);
    CHECK(replacement.m_Id.m_Index == removedId.m_Index);
    CHECK(replacement.m_Id.m_Generation == removedId.m_Generation + 1);
}

TEST_CASE("RenderPrimitive transform updates preserve previous local-to-world", "[Renderer]")
{
    Ant::Render::RenderPrimitive primitive;
    const Ant::Math::Matrix4x4 first =
        Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    const Ant::Math::Matrix4x4 second =
        Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(4.0, 5.0, 6.0));

    CHECK(primitive.m_LocalToWorld.IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));
    CHECK(primitive.m_PreviousLocalToWorld.IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));

    CHECK(primitive.SetLocalToWorld(first));
    CHECK(primitive.m_LocalToWorld.IsNearlyEqual(first));
    CHECK(primitive.m_PreviousLocalToWorld.IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));
    CHECK(Ant::Render::HasDirtyFlag(primitive.m_DirtyFlags, Ant::Render::RenderPrimitiveDirtyFlags::Transform));

    primitive.ClearDirtyFlags();
    CHECK_FALSE(primitive.SetLocalToWorld(first));
    CHECK(primitive.m_PreviousLocalToWorld.IsNearlyEqual(first));
    CHECK(primitive.m_DirtyFlags == Ant::Render::RenderPrimitiveDirtyFlags::None);

    CHECK(primitive.SetLocalToWorld(second));
    CHECK(primitive.m_LocalToWorld.IsNearlyEqual(second));
    CHECK(primitive.m_PreviousLocalToWorld.IsNearlyEqual(first));

    primitive.ClearDirtyFlags();
    CHECK_FALSE(primitive.SetLocalToWorld(second));
    CHECK(primitive.m_LocalToWorld.IsNearlyEqual(second));
    CHECK(primitive.m_PreviousLocalToWorld.IsNearlyEqual(second));
    CHECK(primitive.m_DirtyFlags == Ant::Render::RenderPrimitiveDirtyFlags::None);
}

TEST_CASE("RenderScene removes primitives not seen during sync", "[Renderer]")
{
    Ant::Render::RenderScene scene;
    Ant::Render::RenderPrimitive& first = scene.AddPrimitive(
        Ant::Render::RenderPrimitiveKey{
            .m_Actor = Ant::Scene::ActorHandle(1, 1),
            .m_Component = Ant::Scene::ComponentHandle(1, 1),
        });
    scene.AddPrimitive(
        Ant::Render::RenderPrimitiveKey{
            .m_Actor = Ant::Scene::ActorHandle(2, 1),
            .m_Component = Ant::Scene::ComponentHandle(1, 1),
        });

    const std::uint64_t syncSerial = scene.BeginSync();
    scene.MarkSeen(first, syncSerial);

    CHECK(scene.RemoveUnseen(syncSerial) == 1);
    CHECK(scene.GetPrimitiveCount() == 1);
    CHECK(scene.FindPrimitive(first.m_Key) == &first);
}
