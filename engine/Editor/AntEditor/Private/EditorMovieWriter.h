#pragma once

#include "Misc/Result.h"
#include "Templates/UniquePtr.h"

#include <cstdint>
#include <filesystem>
#include <span>

namespace Ant::Editor
{
    class EditorMovieWriter final
    {
    public:
        EditorMovieWriter();
        ~EditorMovieWriter();
        [[nodiscard]] Status Append(const std::filesystem::path& directory,int rate,std::uint32_t width,
                                    std::uint32_t height,std::uint32_t pitch,std::span<const std::byte> bgra);
        [[nodiscard]] Status Finish();

    private:
        struct State;
        UniquePtr<State> m_State;
    };
}
