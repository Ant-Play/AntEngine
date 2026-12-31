#include "EditorBindings.h"
#include <algorithm>
#include <charconv>
#if defined(_WIN32)
#include <imgui.h>
#endif

namespace Ant::Editor
{
    namespace
    {
        using Command=EditorAction;
        constexpr std::size_t Index(Command action){return static_cast<std::size_t>(action);}
        struct KeyCombination
        {
            bool ctrl,alt,shift;
            std::string_view key;
        };

        KeyCombination Split(std::string_view text)
        {
            const auto remove=[&](std::string_view prefix) {
                if(!text.starts_with(prefix)) return false;
                text.remove_prefix(prefix.size());
                return true;
            };
            return {remove("Ctrl+"),remove("Alt+"),remove("Shift+"),text};
        }

        int FunctionKey(std::string_view key)
        {
            if(key.size()<2 || key.front()!='F' || key[1]=='0') return 0;
            int n=0;
            const auto end=key.data()+key.size();
            const auto result=std::from_chars(key.data()+1,end,n);
            return result.ec==std::errc{} && result.ptr==end && n>0 && n<=12?n:0;
        }

        Status Validate(const std::array<std::string,EditorBindings::Count>& keys)
        {
            for(std::size_t i=0;i<keys.size();++i)
            {
                if(!EditorBindings::Allowed(keys[i]))
                    return Status::Failure("Reserved shortcut. Use a function key or Ctrl + Shift + a letter.");
                for(std::size_t j=0;j<i;++j)
                    if(keys[i]==keys[j]) return Status::Failure("Two commands cannot share "+keys[i]);
            }
            return Status::Success();
        }
    }

    EditorBindings::EditorBindings()
    {
        for(std::size_t i=0;i<Count;++i) m_Letters[i]=Commands[i].shortcut;
    }

    bool EditorBindings::Allowed(std::string_view chord) noexcept
    {
        if(std::ranges::any_of(Commands,[&](const auto& item){return chord==item.shortcut;})) return true;
        const auto [ctrl,alt,shift,key]=Split(chord);
        if(alt) return false;
        if(const int n=FunctionKey(key))
            return n!=2 && n!=8 && n!=9 && n!=10;
        if(key.size()!=1 || key[0]<'A' || key[0]>'Z' || !ctrl) return false;
        // Single-letter navigation, text editing, selection sets, camera
        // bookmarks and application-wide commands retain their existing chords.
        return shift?std::string_view("AGS").find(key)==std::string_view::npos:
                     std::string_view("JMU").find(key)!=std::string_view::npos;
    }

    const char* EditorBindings::Label(EditorAction key) const noexcept
    {
        return Index(key)<Count?m_Letters[Index(key)].c_str():"";
    }

    std::string EditorBindings::Hint(EditorAction action,std::string_view label) const
    {
        return std::string(label)+"   "+Label(action);
    }

    bool EditorBindings::Customized(EditorAction key) const noexcept
    {
        return Index(key)<Count && m_Letters[Index(key)]!=Commands[Index(key)].shortcut;
    }

    Status EditorBindings::Rebind(EditorAction action,std::string_view chord)
    {
        if(Index(action)>=Count || !Allowed(chord)) return Status::Failure(
            "Reserved shortcut. Use a function key or Ctrl + Shift + a letter.");
        for(std::size_t i=0;i<Count;++i)
            if(i!=Index(action) && m_Letters[i]==chord)
                return Status::Failure(std::string(chord)+" is assigned to "+Commands[i].label);
        m_Letters[Index(action)]=chord;
        return Status::Success();
    }

    Status EditorBindings::Restore(std::array<std::string,Count> shortcuts)
    {
        auto status=Validate(shortcuts);
        if(status) m_Letters=std::move(shortcuts);
        return status;
    }

    bool EditorBindings::Pressed(EditorAction action) const
    {
#if defined(_WIN32)
        if(Index(action)>=Count) return false;
        const auto [ctrl,alt,shift,key]=Split(m_Letters[Index(action)]);
        ImGuiKeyChord code=(ctrl?ImGuiMod_Ctrl:0)|(alt?ImGuiMod_Alt:0)|(shift?ImGuiMod_Shift:0);
        if(const int n=FunctionKey(key)) code|=ImGuiKey_F1+n-1;
        else if(key=="Space") code|=ImGuiKey_Space;
        else if(key.size()==1 && key.front()>='A' && key.front()<='Z') code|=ImGuiKey_A+key.front()-'A';
        else return false;
        return ImGui::Shortcut(code,ImGuiInputFlags_RouteGlobal);
#else
        (void)action;
        return false;
#endif
    }

    std::string EditorBindings::Capture()
    {
#if defined(_WIN32)
        const auto& io=ImGui::GetIO();
        std::string prefix;
        if(io.KeySuper) return {};
        if(io.KeyCtrl) prefix+="Ctrl+";
        if(io.KeyAlt) prefix+="Alt+";
        if(io.KeyShift) prefix+="Shift+";
        for(int i=0;i<26;++i)
            if(ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_A+i),false)) return prefix+char('A'+i);
        for(int i=0;i<12;++i)
            if(ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_F1+i),false)) return prefix+"F"+std::to_string(i+1);
        if(ImGui::IsKeyPressed(ImGuiKey_Space,false)) return prefix+"Space";
#endif
        return {};
    }
}
