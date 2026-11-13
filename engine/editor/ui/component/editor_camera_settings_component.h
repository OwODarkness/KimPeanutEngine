#ifndef KPENGINE_EDITOR_CAMERA_SETTINGS_COMPONENT_H
#define KPENGINE_EDITOR_CAMERA_SETTINGS_COMPONENT_H

#include "editor/ui/component/editor_panel_content.h"
#include "editor/scene/scene_camera_settings_view.h"

namespace kpengine::runtime
{
    class ISceneCameraControlSink;
}

namespace kpengine::editor
{
    class EditorCameraSettingsComponent final : public EditorPanelContent
    {
    public:
        explicit EditorCameraSettingsComponent(
            runtime::ISceneCameraControlSink *camera_control_sink);

        void DrawContent(ui::UiContext &context) override;

    private:
        scene::CameraSettingsView view_;
    };
}

#endif
