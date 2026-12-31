#pragma once

#include "Misc/Result.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace Ant::Editor
{
    struct ProjectImage
    {
        std::uint32_t m_Width=0, m_Height=0;
        std::vector<std::uint8_t> m_Pixels;
    };

    enum class ViewportCapture { None, Screenshot, ProjectCover, ProjectPreview };

    // Captures are editor data. Project descriptors and packaged content
    // never depend on their presence.
    [[nodiscard]] Ant::Result<std::filesystem::path,std::string> SaveEditorCapture(
        const std::filesystem::path& projectRoot,ViewportCapture purpose,
        std::uint32_t width,std::uint32_t height,std::uint32_t rowPitch,std::span<const std::byte> bgra);
    [[nodiscard]] Ant::Status SaveSequenceImage(const std::filesystem::path& directory,int frame,
        std::uint32_t width,std::uint32_t height,std::uint32_t rowPitch,std::span<const std::byte> bgra);
    [[nodiscard]] ProjectImage LoadEditorCover(const std::filesystem::path& projectRoot);
}
