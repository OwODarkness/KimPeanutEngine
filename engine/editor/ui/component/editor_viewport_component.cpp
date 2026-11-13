#include "editor/ui/component/editor_viewport_component.h"

#include <utility>

namespace kpengine::editor
{
    EditorViewportComponent::EditorViewportComponent(
        render::RenderSystem *render_system, WindowSystem *window_system,
        input::InputSystem *input_system,
        runtime::ISceneCameraControlSink *camera_control_sink,
        runtime::ISceneSelectionSink *scene_selection_sink,
        ActorEditorModel *actor_model,
        std::function<bool(ui::UiImageId, const graphics::RenderTargetView &)> register_image)
        : view_(render_system, window_system, input_system, camera_control_sink,
                scene_selection_sink, actor_model, std::move(register_image))
    {
    }

    EditorViewportComponent::~EditorViewportComponent() = default;

    void EditorViewportComponent::Update(const bool visible)
    {
        view_.Update(visible);
    }

    void EditorViewportComponent::DrawContent(ui::UiContext &context)
    {
        view_.Draw(context);
    }
}
