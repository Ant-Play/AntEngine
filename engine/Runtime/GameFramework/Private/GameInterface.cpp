#include "GameInterface.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace Ant::Game
{
    using Ant::Application::InputEvent;
    using Ant::Application::InputEventType;

    std::optional<GameplayBinding> RebindableAction(std::string_view name) noexcept
    {
        if (name=="forward") return GameplayBinding::Forward;
        if (name=="backward") return GameplayBinding::Backward;
        if (name=="left") return GameplayBinding::Left;
        if (name=="right") return GameplayBinding::Right;
        if (name=="interact") return GameplayBinding::Interact;
        if (name=="jump") return GameplayBinding::Jump;
        if (name=="sprint") return GameplayBinding::Sprint;
        if (name=="lookLeft") return GameplayBinding::LookLeft;
        if (name=="lookRight") return GameplayBinding::LookRight;
        return {};
    }

    std::optional<std::string> InputToken(const InputEvent& event)
    {
        if (event.m_Type==InputEventType::MouseButtonDown || event.m_Type==InputEventType::MouseButtonUp)
        {
            constexpr const char* names[]{"MouseLeft","MouseRight","MouseMiddle"};
            if (event.m_Mouse.m_Button<3) return names[event.m_Mouse.m_Button];
        }
        if (event.m_Type!=InputEventType::KeyDown && event.m_Type!=InputEventType::KeyUp) return {};
        return GameplayInputBindings::NameOf(event.m_Key.m_KeyCode);
    }

    bool ApplyOverrides(const GameplayInputBindings& defaults, const UserControls& settings,
                        GameplayInputBindings& output)
    {
        auto pending=defaults;
        for (const auto& [action,input] : settings.m_Keys)
        {
            const auto binding=RebindableAction(action);
            if (!binding) return false;
            pending.Clear(*binding);
        }
        for (const auto& [action,input] : settings.m_Keys)
            if (!pending.Bind(*RebindableAction(action),input)) return false;
        output=pending;
        return true;
    }

    void ProjectActions::SetSources(std::vector<ActionSource> sources)
    {
        for (const auto& source:sources)
        {
            const bool pointer=source.m_Input=="MouseX" || source.m_Input=="MouseY" || source.m_Input=="Wheel";
            if (source.m_Name.empty() || !std::isfinite(source.m_Scale) ||
                (!pointer && !GameplayInputBindings::ValidDeviceInput(source.m_Input)) ||
                (pointer && !source.m_bAxis))
                throw std::invalid_argument("invalid input source for "+source.m_Name);
        }
        std::ranges::stable_sort(sources, std::greater<>(), &ActionSource::m_Priority);
        m_Sources=std::move(sources);
        m_Pulses.clear();
        m_Active.clear();
    }

    void ProjectActions::SetContext(InputContext context)
    {
        if (context==m_Context) return;
        m_Context=context;
        m_Pulses.clear();
        m_Active.clear();
    }

    bool ProjectActions::Handle(const InputEvent& event)
    {
        const auto type=event.m_Type;
        if (type==InputEventType::FocusLost || type==InputEventType::FocusGained)
        {
            m_bFocused=type==InputEventType::FocusGained;
            m_Active.clear();
            m_Pulses.clear();
            return false;
        }
        if (!m_bFocused || m_Sources.empty()) return false;
        const auto token=InputToken(event);
        bool consumed=false;
        std::array<bool,2> axes{};
        for (std::size_t i=0; i<m_Sources.size(); ++i)
        {
            const auto& source=m_Sources[i];
            if (source.m_Context!=m_Context) continue;
            if (type==InputEventType::MouseDelta || type==InputEventType::MouseWheel)
            {
                const bool wheel=type==InputEventType::MouseWheel;
                if (wheel ? source.m_Input!="Wheel" : source.m_Input!="MouseX" && source.m_Input!="MouseY")
                    continue;
                const int axis=source.m_Input=="MouseY" ? 1 : 0;
                if (std::exchange(axes[axis],true)) continue;
                const auto value=wheel ? event.m_Mouse.m_WheelDelta : axis ? event.m_Mouse.m_Y : event.m_Mouse.m_X;
                m_Pulses[source.m_Name]+=source.m_Scale*value;
                consumed=true;
            }
            else if (token && source.m_Input==*token)
            {
                const bool down=type==InputEventType::KeyDown || type==InputEventType::MouseButtonDown;
                if (!down) m_Active.erase(i);
                else if (!event.m_Key.m_bIsRepeat && m_Active.emplace(i,source.m_Scale).second && !source.m_bAxis)
                    m_Pulses[source.m_Name]=source.m_Scale;
                return true;
            }
        }
        return consumed;
    }

    std::map<std::string,double> ProjectActions::Sample()
    {
        auto result=std::exchange(m_Pulses,{});
        for (const auto& [i,value] : m_Active)
            if (m_Sources[i].m_bAxis) result[m_Sources[i].m_Name]+=value;
        return result;
    }
}
