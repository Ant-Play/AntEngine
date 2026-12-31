#pragma once

#include "AssetImporter.h"

#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <thread>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace Ant::Editor
{
    class EditorContext;
    class StartupGeometryReads;

    // One document-open operation. Only file-backed native meshes and textures
    // can be decoded ahead of demand. The manager still acquires, validates and
    // binds every result on its owner thread in the original order.
    class EditorSceneImports final
    {
    public:
        EditorSceneImports(EditorContext& editor, bool allow);
        ~EditorSceneImports();
        EditorSceneImports(const EditorSceneImports&) = delete;
        EditorSceneImports& operator=(const EditorSceneImports&) = delete;

        void Schedule(const Asset::AssetData& scene);
        void PublishPreviews() noexcept;
        [[nodiscard]] std::optional<Asset::AssetImportResult> Take(const Asset::AssetData& asset);

    private:
        struct FileStamp
        {
            std::uintmax_t size = 0;
            std::filesystem::file_time_type time;
            friend bool operator==(const FileStamp&, const FileStamp&) = default;
        };
        struct Job
        {
            const Asset::AssetData* input;
            FileStamp stamp;
            bool visited = false;
            double decodeMs = 0;
            std::future<Asset::AssetImportResult> result;
        };

        static std::optional<FileStamp> Stamp(const std::filesystem::path& file);
        void FillWindow();
        void Run(std::stop_token stop);

        EditorContext& m_Context;
        std::vector<Job> m_Queue;
        std::map<Asset::AssetPath, std::size_t> m_Index;
        std::size_t m_Next = 0, m_Active = 0;
        std::uintmax_t m_InFlightBytes = 0, m_MaxBytes = 0;
        std::size_t m_Limit = 0;
        bool m_Started = false;
        double m_MeshWaitMs = 0, m_MeshDecodeMs = 0, m_TextureDecodeMs = 0, m_LongestWaitMs = 0;
        std::shared_ptr<StartupGeometryReads> m_Geometry;
        using Decode = std::packaged_task<Asset::AssetImportResult()>;
        std::mutex m_Mutex;
        std::condition_variable m_Wake;
        std::deque<Decode> m_Work;
        // Join before releasing the work queue, snapshots or synchronization objects.
        std::vector<std::jthread> m_Workers;
    };
}
