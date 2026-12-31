#pragma once

#include "ManagedComponent.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>

namespace Ant::GameBuild { struct ManagedPublishResult; }

namespace Ant::Editor
{
    // Only the owner thread reads or changes the published schema. The job owns
    // its project paths, never an EditorContext, actor or inspector draft.
    class EditorManagedTypes final
    {
    public:
        struct Source
        {
            std::filesystem::path file;
            std::filesystem::path root;
            bool loadPrior = false;
            std::weak_ptr<const std::atomic_bool> playRequested;
        };
        struct Result
        {
            std::optional<Script::ManagedComponentSchema> schema;
            std::optional<bool> cacheHit;
            std::string error;
            double elapsedMs = 0;
            std::shared_ptr<const GameBuild::ManagedPublishResult> build;
        };

        using Builder = std::function<Result(const Source&)>;
        explicit EditorManagedTypes(Builder builder = Build);
        void Reset();
        void Request(const std::filesystem::path& file, const std::filesystem::path& root, bool refresh);
        void SetPlayRequested(bool requested) noexcept
        {
            if (m_PlayRequested) m_PlayRequested->store(requested);
        }
        void Poll();
        void Require(const std::filesystem::path& file, const std::filesystem::path& root, bool refresh);

        [[nodiscard]] bool Pending() const noexcept { return m_Current || m_Next.has_value(); }
        [[nodiscard]] const Script::ManagedComponentSchema& Schema() const noexcept { return m_Schema; }
        [[nodiscard]] const std::string& Diagnostic() const noexcept { return m_Error; }
        [[nodiscard]] std::optional<bool> CacheHit() const noexcept { return m_CacheHit; }
        [[nodiscard]] double ElapsedMs() const noexcept { return m_ElapsedMs; }
        [[nodiscard]] const GameBuild::ManagedPublishResult* Prepared() const noexcept
        {
            return Pending() || !m_Error.empty() ? nullptr : m_Prepared.get();
        }

    private:
        static Result Build(const Source& source);
        void Accept(Result result);
        void Advance(bool wait);

        Builder m_Build;
        std::shared_ptr<const GameBuild::ManagedPublishResult> m_Prepared;
        Script::ManagedComponentSchema m_Schema;
        std::optional<bool> m_CacheHit;
        std::string m_Error;
        double m_ElapsedMs = 0;
        bool m_Checked = false;
        bool m_Current = false;
        std::shared_ptr<std::atomic_bool> m_PlayRequested;
        std::optional<Source> m_Next;
        std::future<Result> m_Active;
    };
}
