#ifndef KPENGINE_EDITOR_VIEWPORT_COMPONENT_H
#define KPENGINE_EDITOR_VIEWPORT_COMPONENT_H

#include <functional>

#include "editor/scene/scene_viewport_view.h"
#include "editor/ui/component/editor_panel_content.h"

namespace kpengine::render
{
    class RenderSystem;
}

namespace kpengine
{
    class WindowSystem;
    namespace input
    {
        class InputSystem;
    }
    namespace runtime
    {
        class ISceneCameraControlSink;
        class ISceneSelectionSink;
    }
}

namespace kpengine::editor
{
    class ActorEditorModel;

    // Draws the borrowed scene output through Editor's opaque image registration.
    class EditorViewportComponent final : public EditorPanelContent
    {
    public:
        EditorViewportComponent(render::RenderSystem *render_system,
                                WindowSystem *window_system,
                                input::InputSystem *input_system,
                                runtime::ISceneCameraControlSink *camera_control_sink,
                                runtime::ISceneSelectionSink *scene_selection_sink,
                                ActorEditorModel *actor_model,
                                std::function<bool(ui::UiImageId,
                                    const graphics::RenderTargetView &)> register_image);
        ~EditorViewportComponent() override;

        void DrawContent(ui::UiContext &context) override;
        void DrawFullscreen(ui::UiContext &context) { view_.Draw(context, true); }

    private:
        void Update(bool visible) override;
        scene::SceneViewportView view_;
    };
}

#endif
