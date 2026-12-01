#include "CookReportRollback.h"
#include "Misc/Guid.h"

#include <catch_amalgamated.hpp>

#include <fstream>
#include <iterator>

namespace
{
    namespace fs = std::filesystem;
    using Ant::Core::ToNativeIoPath;

    struct ReportFixture final
    {
        fs::path m_Root = fs::current_path() / ("ant-report-rollback-" + Ant::Guid::NewGuid().ToString());
        fs::path m_Deep = m_Root / std::string(85, 'a') / std::string(85, 'b') / std::string(85, 'c');

        ReportFixture() { fs::create_directories(ToNativeIoPath(m_Deep)); }

        ~ReportFixture()
        {
            std::error_code ignored;
            fs::remove_all(ToNativeIoPath(m_Root), ignored);
        }
    };

    void Write(const fs::path& path, std::string_view bytes)
    {
        std::ofstream file(ToNativeIoPath(path), std::ios::binary | std::ios::trunc);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        file.close();
        REQUIRE(static_cast<bool>(file));
    }

    std::string Read(const fs::path& path)
    {
        std::ifstream file(ToNativeIoPath(path), std::ios::binary);
        REQUIRE(static_cast<bool>(file));
        return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
    }
}

TEST_CASE("Cook report rollback acts only on the installed identity on long paths", "[Cook][Stage]")
{
    ReportFixture fixture;
    const auto candidate = fixture.m_Deep / "Cook.json";
    const auto target = fixture.m_Deep / "Stage.cook.json";
    const auto displaced = fixture.m_Deep / "MovedByAnotherProcess.json";
    REQUIRE(target.native().size() >= MAX_PATH);
    Write(candidate, "owned cook report");

    SECTION("The owned report can be rolled back")
    {
        {
            const Ant::Cook::CookReportRollback rollback(candidate, target);
            REQUIRE(MoveFileExW(ToNativeIoPath(candidate).c_str(), ToNativeIoPath(target).c_str(), 0) != 0);
            CHECK(rollback.RemoveIfUnchanged());
        }
        CHECK_FALSE(fs::exists(ToNativeIoPath(target)));
    }

    SECTION("A replacement report survives rollback")
    {
        {
            const Ant::Cook::CookReportRollback rollback(candidate, target);
            REQUIRE(MoveFileExW(ToNativeIoPath(candidate).c_str(), ToNativeIoPath(target).c_str(), 0) != 0);
            REQUIRE(MoveFileExW(ToNativeIoPath(target).c_str(), ToNativeIoPath(displaced).c_str(), 0) != 0);
            Write(target, "report from another process");
            CHECK_FALSE(rollback.RemoveIfUnchanged());
        }
        CHECK(Read(target) == "report from another process");
        CHECK(Read(displaced) == "owned cook report");
    }
}
