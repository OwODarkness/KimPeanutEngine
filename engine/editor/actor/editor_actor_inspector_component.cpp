#include "editor/actor/editor_actor_inspector_component.h"

#include "runtime/input/input_system.h"
#include "runtime/runtime_camera_control.h"
#include "runtime/window/window_system.h"

namespace kpengine::editor
{
    EditorActorInspectorComponent::EditorActorInspectorComponent(
        ActorEditorModel &model, WindowSystem *window_system,
        input::InputSystem *input_system,
        runtime::ISceneCameraControlSink *camera_control_sink)
        : view_(model), window_system_(window_system), input_system_(input_system),
          camera_control_sink_(camera_control_sink)
    {
    }

    EditorActorInspectorComponent::~EditorActorInspectorComponent()
    {
        ReleaseValueMouseCapture();
    }

    void EditorActorInspectorComponent::Update(const bool visible)
    {
        if (!visible)
            ReleaseValueMouseCapture();
    }

    void EditorActorInspectorComponent::ReleaseValueMouseCapture()
    {
        if (!value_mouse_captured_)
            return;

        if (window_system_ != nullptr)
            window_system_->SetMouseCapture(false);
        if (input_system_ != nullptr)
            input_system_->ResetCursorTracking();
        value_mouse_captured_ = false;
    }

    void EditorActorInspectorComponent::UpdateValueMouseCapture(
        const bool numeric_control_active)
    {
        if (numeric_control_active && !value_mouse_captured_ && window_system_ != nullptr)
        {
            if (camera_control_sink_ != nullptr)
                camera_control_sink_->SetSceneCameraControlCaptured(false);
            window_system_->SetMouseCapture(true);
            if (input_system_ != nullptr)
                input_system_->ResetCursorTracking();
            value_mouse_captured_ = true;
        }
        else if (!numeric_control_active)
        {
            ReleaseValueMouseCapture();
        }
    }

    void EditorActorInspectorComponent::DrawContent(ui::UiContext &context)
    {
        UpdateValueMouseCapture(view_.Draw(context));
    }
}
