#include "editor/ui/component/editor_camera_settings_component.h"

namespace kpengine::editor
{
    EditorCameraSettingsComponent::EditorCameraSettingsComponent(
        runtime::ISceneCameraControlSink *camera_control_sink)
        : view_(camera_control_sink)
    {
    }

    void EditorCameraSettingsComponent::DrawContent(ui::UiContext &context)
    {
        view_.Draw(context);
    }
}
