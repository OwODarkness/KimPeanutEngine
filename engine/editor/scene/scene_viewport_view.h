#ifndef KPENGINE_EDITOR_SCENE_VIEWPORT_VIEW_H
#define KPENGINE_EDITOR_SCENE_VIEWPORT_VIEW_H

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>

#include "editor/ui/api/editor_ui/ui_types.h"
#include "graphics/backend/common/render_target.h"

namespace kpengine
{
    class WindowSystem;
    namespace input { class InputSystem; }
    namespace render { class RenderSystem; }
    namespace runtime
    {
        class ISceneCameraControlSink;
        class ISceneSelectionSink;
    }
}

namespace kpengine::editor
{
    class ActorEditorModel;
}

namespace kpengine::editor::ui { class UiContext; }

namespace kpengine::editor::scene
{
    class TransformGizmo;

    class SceneViewportView final
    {
    public:
        // Service pointers are borrowed from application composition; the image
        // registration callback is owned by this view.
        SceneViewportView(render::RenderSystem *render_system,
                          WindowSystem *window_system,
                          input::InputSystem *input_system,
                          runtime::ISceneCameraControlSink *camera_control_sink,
                          runtime::ISceneSelectionSink *scene_selection_sink,
                          ::kpengine::editor::ActorEditorModel *actor_model,
                          std::function<bool(ui::UiImageId,
                              const graphics::RenderTargetView &)> register_image);
        ~SceneViewportView();
        SceneViewportView(const SceneViewportView &) = delete;
        SceneViewportView &operator=(const SceneViewportView &) = delete;
        SceneViewportView(SceneViewportView &&) = delete;
        SceneViewportView &operator=(SceneViewportView &&) = delete;

        void Update(bool visible);
        void Draw(ui::UiContext &context, bool fullscreen = false);

    private:
        void SetCameraCapture(bool captured);
        void RequestScenePick(const ui::UiRect &image_bounds, ui::UiVec2 pointer,
                              const graphics::RenderTargetView &view) const;

        render::RenderSystem *render_system_ = nullptr;
        std::function<bool(ui::UiImageId, const graphics::RenderTargetView &)> register_image_;
        WindowSystem *window_system_ = nullptr;
        input::InputSystem *input_system_ = nullptr;
        runtime::ISceneCameraControlSink *camera_control_sink_ = nullptr;
        runtime::ISceneSelectionSink *scene_selection_sink_ = nullptr;
        std::unique_ptr<TransformGizmo> transform_gizmo_;
        bool camera_capture_active_ = false;
        std::uint64_t key_listener_ = 0;
        std::atomic<bool> view_toggle_pending_{false};
    };
}

#endif
