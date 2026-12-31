#pragma once

#include "LevelSequence.h"
#include "Misc/Result.h"
#include "Templates/SharedPtr.h"

#include <cstdint>
#include <filesystem>
#include <future>
#include <vector>
#include <span>

namespace Ant::Editor
{
    class EditorContext;
    class EditorMovieWriter;

    struct SequenceOutputSize
    {
        std::uint32_t m_Width=0,m_Height=0;

        [[nodiscard]] constexpr bool IsViewport() const noexcept {return !m_Width && !m_Height;}
        [[nodiscard]] constexpr bool Supported(bool movie) const noexcept
        {
            // Cap both dimensions and total render-target storage. Accept portrait and square frames.
            return m_Width>=128 && m_Height>=128 && m_Width<=3840 && m_Height<=3840 &&
                m_Width*m_Height<=3840u*2160u && (!movie || ((m_Width|m_Height)&1u)==0);
        }
    };

    // The interactive timeline can have one atomic write in flight and one
    // successor. Every edit retains its individual undo point. Synchronous
    // callers, export and document transitions drain the writes first.
    class EditorSequence final
    {
    public:
        EditorSequence()=default;
        ~EditorSequence();
        EditorSequence(const EditorSequence&)=delete;
        EditorSequence& operator=(const EditorSequence&)=delete;
        using Clip=Render::LevelSequence;
        using Key=Render::SequenceKey;
        using Id=Scene::SceneObjectId;

        [[nodiscard]] Status Open(const EditorContext& context);
        [[nodiscard]] Status Reload(const EditorContext& context);
        void Close();
        // Scope this to interactive panel commands. Script and command-line
        // operations keep the original synchronous save/error contract.
        class InteractiveEdits
        {
        public:
            explicit InteractiveEdits(EditorSequence& target) noexcept : m_Target(target) {++m_Target.m_Interactive;}
            ~InteractiveEdits() {--m_Target.m_Interactive;}
            InteractiveEdits(const InteractiveEdits&)=delete;
            InteractiveEdits& operator=(const InteractiveEdits&)=delete;
        private:
            EditorSequence& m_Target;
        };
        [[nodiscard]] bool Saving() const noexcept {return m_Writing.valid();}
        [[nodiscard]] bool Unwritten() const noexcept {return m_Unwritten;}
        [[nodiscard]] Status FlushWrites();
        [[nodiscard]] Status RetryWrite();
        [[nodiscard]] Status PreserveDraft();
        [[nodiscard]] Status DiscardDraft(const EditorContext& context);
        [[nodiscard]] const std::filesystem::path& DraftPath() const noexcept { return m_DraftPath; }
        void Synchronize(const EditorContext& context);
        void Advance(double seconds) noexcept;
        void Seek(double frame,bool preview=true) noexcept;
        void TogglePlay() noexcept;
        void StopPreview() noexcept;
        [[nodiscard]] bool IsOpen() const noexcept {return m_Open;}
        [[nodiscard]] bool Viewing() const noexcept {return m_Open && m_Preview;}
        [[nodiscard]] bool Running() const noexcept {return m_Running;}
        [[nodiscard]] bool HasCamera() const noexcept;
        [[nodiscard]] bool CanEdit() const noexcept {return m_Open && !m_Path.empty() && m_Error.empty();}
        [[nodiscard]] bool CanUndo() const noexcept {return CanEdit() && m_Cursor>0;}
        [[nodiscard]] bool CanRedo() const noexcept {return CanEdit() && m_Cursor+1<m_History.size();}
        [[nodiscard]] const Clip& Data() const noexcept {return m_Clip;}
        [[nodiscard]] double Frame() const noexcept {return m_Frame>m_Clip.m_LastFrame?double(m_Clip.m_LastFrame):m_Frame;}
        [[nodiscard]] int Current() const noexcept;
        [[nodiscard]] const std::string& Issue() const noexcept {return m_Error;}
        [[nodiscard]] std::size_t Revision() const noexcept {return m_Revision;}
        [[nodiscard]] Status Commit(Clip clip);
        [[nodiscard]] Status History(bool redo);
        [[nodiscard]] Status KeyActors(const EditorContext& context);
        [[nodiscard]] Status KeyCamera(const EditorContext& context,int bookmark=-1);
        [[nodiscard]] Status AddMarker(std::string label);
        [[nodiscard]] Status ApplyPose(EditorContext& context,int track);

        struct Export
        {
            int m_First=0,m_Last=0,m_Next=0,m_Warmup=0;
            std::uint32_t m_Width=0,m_Height=0;
            double m_Restore=0;
            bool m_Preview=false;
            std::filesystem::path m_Directory;
            Ant::SharedPtr<EditorMovieWriter> m_Movie;
            SequenceOutputSize m_Resolution;
        };
        static constexpr int WarmupFrames=12;
        [[nodiscard]] const Export* Output() const noexcept {return m_Export?&*m_Export:nullptr;}
        [[nodiscard]] Status BeginExport(const EditorContext& context,int first,int last,bool movie=false,
                                         SequenceOutputSize resolution={});
        [[nodiscard]] bool NeedsCapture(bool preparing=false) noexcept;
        [[nodiscard]] Status ExportFrame(std::uint32_t width,std::uint32_t height,std::uint32_t pitch,
                                         std::span<const std::byte> pixels);
        void CancelExport() noexcept;
        bool m_Loop=true;
        float m_Rate=1.f;
    private:
        friend class EditorContext;
        EditorSequence& operator=(EditorSequence&&)=default;
        using WriteResult=Ant::Result<std::string,std::string>;
        static WriteResult Publish(const std::filesystem::path& path,std::string_view data,std::string_view expected);
        [[nodiscard]] Status Write(std::string_view data);
        [[nodiscard]] Status CollectWrites(bool wait);
        void BeginWrite(std::string bytes);
        unsigned m_Interactive=0;
        bool m_Unwritten=false;
        std::filesystem::path m_DraftPath;
        std::future<WriteResult> m_Writing;
        std::string m_Successor;
        [[nodiscard]] bool Matches(const EditorContext& context) const;
        void Invalidate(std::string error);
        std::vector<std::string> m_History;
        std::size_t m_Cursor=0,m_Revision=0;
        Clip m_Clip;
        Guid m_Document;
        std::filesystem::path m_Path,m_Project,m_Level;
        std::string m_Error,m_Fingerprint;
        double m_Frame=0;
        bool m_Open=false,m_Running=false,m_Preview=false;
        std::optional<Export> m_Export;
    };
}
