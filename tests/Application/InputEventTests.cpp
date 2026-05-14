#include <Ant/Application/InputEvent.h>
#include <Ant/Application/WindowDesc.h>

#include <catch_amalgamated.hpp>

TEST_CASE("WindowDesc defaults match the first Sandbox window", "[Application][Window]")
{
    const Ant::Application::WindowDesc desc;

    CHECK(desc.m_Title == "AntEngine");
    CHECK(desc.m_Width == 1280);
    CHECK(desc.m_Height == 720);
    CHECK(desc.m_bResizable);
    CHECK(desc.m_bDecorated);
    CHECK(desc.m_bAcceptsInput);
    CHECK(desc.m_bShowImmediately);
}

TEST_CASE("Input events store normalized key data", "[Application][Input]")
{
    Ant::Application::InputEvent event;
    event.m_Type = Ant::Application::InputEventType::KeyDown;
    event.m_Key.m_KeyCode = 65;
    event.m_Key.m_CharacterCode = 'A';
    event.m_Key.m_bIsRepeat = true;

    CHECK(event.m_Type == Ant::Application::InputEventType::KeyDown);
    CHECK(event.m_Key.m_KeyCode == 65);
    CHECK(event.m_Key.m_CharacterCode == 'A');
    CHECK(event.m_Key.m_bIsRepeat);
}
