#ifndef KPENGINE_EDITOR_UI_H
#define KPENGINE_EDITOR_UI_H

#include <deque>
#include <mutex>
#include <vector>
#include <memory>
#include <functional>
#include <optional>
#include <cstdint>
#include <string_view>
#include <string>
#include "base/type.h"
#include "runtime/asset/editor/asset_browser_model.h"
#include "runtime/asset/editor/asset_reference_view_model.h"
#include "editor/settings/editor_layout_settings.h"
#include "editor/ui/editor_panel_command_provider.h"
#include "editor/ui/editor_workspace_command_provider.h"
#include "editor/scene/scene_editor_workspace.h"
#include "editor/workspace/editor_workspace.h"
#include "graphics/backend/common/editor_presentation_bridge.h"
#include "graphics/backend/common/render_target.h"
#include "editor/ui/api/editor_ui/ui_session.h"
#include "editor/ui/api/editor_ui/ui_color.h"
#include "editor/ui/host/editor_ui_host.h"
#include "runtime/runtime_startup.h"

namespace kpengine
{
    class WindowSystem;
    class MemoryStatsSampler;
    namespace runtime
    {
        class Engine;
        class RuntimeScreenshotService;
        namespace command
        {
            class CommandRegistry;
        }
    }
    namespace input
    {
        class InputSystem;
    }
    namespace render
    {
        class RenderSystem;
    }
        namespace runtime
        {
            class ISceneCameraControlSink;
            class ISceneSelectionSink;
        }
    namespace reflection
    {
        class IReflectionCatalog;
    }
    namespace gameplay
    {
        class IGameplayEditorSnapshotSource;
        class IGameplayEditorEditSink;
    }
    namespace asset
    {
        // The Asset-owned catalog boundary. Only this interface crosses into the Editor;
        // the provider that implements it stays Runtime's business.
        class IAssetCatalogSnapshotSource;
    }
}

namespace kpengine::editor::scene { class SceneEditorDiagnostics; }

struct ImFont;
struct ImVec2;

namespace kpengine::editor
{
    namespace startup { class StartupLoadingView; }

    inline constexpr const char *kEditorAssetReferenceViewerId =
        "asset_reference_viewer";
    inline constexpr std::string_view kEditorSettingsPanelId = "settings";

    class IEditorImguiRenderer;
    class IEditorImguiWSI;
    class EditorUIComponent;
    class EditorPanelContent;
    class ActorEditorModel;
    class EditorConsoleComponent;
    struct EditorWorkspacePanelContribution;

    // Parameter bundle for EditorUI::Initialize, so the signature doesn't grow with each
    // injected dependency (mirrors EditorContextInitInfo / WindowCreateInfo). Members are
    // defaulted: a null engine/memory_sampler just omits the profile bar.
    struct EditorUIInitInfo
    {
        WindowHandle window = nullptr;
        graphics::IEditorPresentationBridge *editor_presentation_bridge = nullptr;
        runtime::Engine *engine = nullptr;
        MemoryStatsSampler *memory_sampler = nullptr;
        render::RenderSystem *render_system = nullptr;
        runtime::command::CommandRegistry *command_registry = nullptr;
        ui::UiSnapshotStore *snapshot_store = nullptr;
        input::InputSystem *input_system = nullptr;
        WindowSystem *window_system = nullptr;
        runtime::ISceneCameraControlSink *camera_control_sink = nullptr;
        runtime::ISceneSelectionSink *scene_selection_sink = nullptr;
        const reflection::IReflectionCatalog *reflection_catalog = nullptr;
        gameplay::IGameplayEditorSnapshotSource *actor_snapshot_source = nullptr;
        gameplay::IGameplayEditorEditSink *actor_edit_sink = nullptr;
        // Null is supported and expected in lifecycle tests: the browser it feeds is then
        // disabled rather than absent, so nothing has to null-check a panel.
        asset::IAssetCatalogSnapshotSource *asset_catalog_source = nullptr;
        std::function<runtime::StartupSnapshot()> startup_snapshot_source;
        std::function<std::unique_ptr<IEditorImguiRenderer>(GraphicsAPIType)>
            renderer_factory;
        std::function<std::unique_ptr<IEditorImguiWSI>()> wsi_factory;
        // Standalone hosts may use the editor's ImGui presentation backend
        // without adopting the scene editor's color policy.
        std::optional<ui::UiColor> background_color_override;
    };

    class EditorUI
    {
    public:
        EditorUI();
        ~EditorUI();

        void Initialize(const EditorUIInitInfo &init_info);
        void InitializeViewer(const EditorUIInitInfo &init_info,
                              std::function<void()> viewer_content);
        void InitializeUiViewer(const EditorUIInitInfo &init_info,
                                std::function<void(ui::UiContext &)> viewer_content);
        void InitializePresentation(const EditorUIInitInfo &init_info);
        void SetActorInspectionServices(
            const reflection::IReflectionCatalog *reflection_catalog,
            gameplay::IGameplayEditorSnapshotSource *actor_snapshot_source,
            gameplay::IGameplayEditorEditSink *actor_edit_sink);
        // Pre-promotion setter, alongside SetActorInspectionServices: both hand over
        // borrowed Runtime interfaces the render thread must have before it builds the
        // workspace tools, and both must be called before PromoteToWorkspace().
        void SetAssetCatalogSnapshotSource(asset::IAssetCatalogSnapshotSource *source);
        // Runtime supplies the currently loaded level identity at the promotion barrier;
        // the Editor resolves it to a catalog stable key after the snapshot is captured.
        void SetActiveLevelAsset(asset::AssetID level_asset) noexcept;
        void SetBackgroundColor(ui::UiColor color);
        // Feature editors contribute a generic hosted panel before promotion. The
        // workspace owns it after registration; this UI layer knows no feature type.
        void AddWorkspacePanel(std::string id, std::string title,
                               std::unique_ptr<EditorPanelContent> panel,
                               bool open = true,
                               std::optional<std::string> region =
                                   std::optional<std::string>{"tool_row"});
        void PromoteToWorkspace();
        void BeginClosing();
        bool RenderLoading();
        bool Render();
        void Close();
        void BeginDraw();
        void EndDraw();
        void SetUiObservationEnabled(bool enabled) noexcept;
        const std::vector<ui::UiNodeObservation> &GetLastUiObservation() const noexcept
        {
            return presentation_host_.LastObservation();
        }
        bool RegisterRenderTargetImage(ui::UiImageId id,
                                       const graphics::RenderTargetView &view);
        ui::UiSessionId SessionId() const noexcept { return presentation_host_.SessionId(); }

        double GetLastRenderTimeMs() const noexcept { return last_render_time_ms_; }
        ImFont *GetCodeFont() const noexcept { return presentation_host_.CodeFont(); }
        double GetLastImGuiBuildTimeMs() const noexcept
        {
            return last_imgui_build_time_ms_;
        }
        double GetLastImGuiSubmitTimeMs() const noexcept
        {
            return last_imgui_submit_time_ms_;
        }

    private:
        // Backend factory (chosen by the active graphics API) and the panel builders
        // that assemble the tool tree. Each panel is one helper — Initialize stays an
        // orchestration list instead of one long build routine.
        void BuildMenuBar(render::RenderSystem *render_system);
        // Panel factories: these return a component that EditorUI does not own, so the
        // dock host can take it. No build step holds a pointer into the component tree.
        std::unique_ptr<EditorPanelContent> BuildViewportPanel();
        std::unique_ptr<EditorPanelContent> BuildCameraSettingsPanel();
        std::unique_ptr<EditorPanelContent> BuildWorldOutlinerPanel();
        std::unique_ptr<EditorPanelContent> BuildActorInspectorPanel();
        // The browser is a dock panel like any other; it owns no window geometry, so its
        // movability comes from being dragged between docks.
        std::unique_ptr<EditorPanelContent> BuildAssetBrowserPanel();
        std::unique_ptr<EditorPanelContent> BuildAssetReferencePanel();
        // The dock host: it owns every workspace panel and draws one window per dock.
        // Also applies the persisted placements, which is why it runs late — a placement
        // names a panel that has to be registered first.
        void BuildWorkspace(runtime::command::CommandRegistry *command_registry,
                            bool actor_tools_available);
        void BuildProfileBar(runtime::Engine *engine, MemoryStatsSampler *memory_sampler,
                             render::RenderSystem *render_system);
        // Creates the actor model the outliner and inspector borrow. False when Runtime
        // has not published the reflection bridge, in which case neither is built.
        bool BuildActorTools();
        void BuildLoadingTree();
        void BuildStartupProfilerWindow();
        runtime::StartupSnapshot CaptureStartupSnapshotForFrame();
        bool RenderActiveTree();

        void LoadLayoutState();
        bool SaveLayoutState();
        // Binds the Tool > Capture Screenshot command to the runtime export path.
        void TriggerScreenshot();
        void OpenAssetReferenceViewer();
        void RegisterPanelCommands();
        bool EnqueuePanelCommand(EditorPanelCommandRequest request);
        void DrainPanelCommands();
        void FailQueuedPanelCommands(std::string_view diagnostic);
        void RegisterWorkspaceCommands();
        bool EnqueueWorkspaceCommand(EditorWorkspaceCommandRequest request);
        void DrainWorkspaceCommands();
        void FailQueuedWorkspaceCommands(std::string_view diagnostic);
        void ResetWorkspaceToDefaults();

        // The UI is decoupled from any graphics API: the WSI feeds ImGui window
        // events, the renderer draws ImGui with the active backend (GL/Vulkan).
        EditorUiHost presentation_host_;
        std::unique_ptr<startup::StartupLoadingView> startup_loading_view_;
        std::optional<runtime::StartupSnapshot> frame_startup_snapshot_;
        std::optional<std::uint64_t> frame_startup_snapshot_id_;
        bool ui_observation_enabled_ = false;
        bool workspace_promoted_ = false;
        bool closing_ = false;
        bool viewer_mode_ = false;
        bool glow_enabled_ = true;
        EditorUIInitInfo init_info_{};
        std::function<void()> viewer_content_;
        std::function<void(ui::UiContext &)> ui_viewer_content_;
        double last_render_time_ms_ = 0.0;
        double last_imgui_build_time_ms_ = 0.0;
        double last_imgui_submit_time_ms_ = 0.0;

        // Runtime export path for the render-capture command. Borrowed service,
        // built from the render system's capture service when the UI initializes.
        std::unique_ptr<runtime::RuntimeScreenshotService> screenshot_service_;

        // Commands arrive on the Runtime game thread, but panel placement and ImGui focus
        // belong to the render thread. Requests remain value-only until the next UI frame.
        std::vector<runtime::command::CommandRegistration> panel_command_registrations_;
        std::mutex panel_command_mutex_;
        std::deque<EditorPanelCommandRequest> panel_command_requests_;
        std::vector<runtime::command::CommandRegistration> workspace_command_registrations_;
        std::mutex workspace_command_mutex_;
        std::deque<EditorWorkspaceCommandRequest> workspace_command_requests_;

        // Declared before the component tree so components are destroyed first;
        // all of them borrow this model and the injected Runtime interfaces.
        std::unique_ptr<ActorEditorModel> actor_model_;

        // Workspace callbacks borrow their panel owners. Declare the panel vector before
        // the host so the host (and its callbacks) are destroyed first.
        std::vector<std::unique_ptr<EditorPanelContent>> workspace_panels_;
        std::unique_ptr<scene::SceneEditorDiagnostics> scene_diagnostics_;
        std::unique_ptr<EditorWorkspace> workspace_;
        EditorConsoleComponent *console_panel_ = nullptr;
        std::uint64_t console_hotkey_listener_ = 0;

        // The Asset Browser's state. Declared before components_ for the same reason as the
        // models above: the panel borrows it, so the panel must be destroyed first. It
        // borrows the injected catalog source, which Runtime owns and outlives this object.
        AssetBrowserModel asset_browser_model_;
        AssetReferenceViewModel asset_reference_model_;
        std::optional<std::uint64_t> active_level_asset_pack_;

        // Legacy scene-layout data is retained only at the persistence boundary. Runtime
        // panel and split state lives in EditorWorkspaceModel.
        EditorLayoutState loaded_layout_state_;
        std::optional<WorkspaceLayoutState> loaded_workspace_state_;
        WorkspaceLayoutState default_workspace_state_;
        WorkspaceLayoutState saved_workspace_state_;
        bool layout_save_pending_ = false;

        // The settings window borrows this model and Runtime access interface. It is
        // destroyed first, before either the model or Runtime-owned access can expire.
        std::vector<std::unique_ptr<EditorWorkspacePanelContribution>>
            workspace_panel_contributions_;
        std::vector<std::unique_ptr<EditorUIComponent>> components_;
        std::vector<std::unique_ptr<EditorPanelContent>> loading_components_;
    };

}

#endif //KPENGINE_EDITOR_UI_H
