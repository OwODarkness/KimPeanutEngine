#include "editor/scene/scene_camera_settings_view.h"

#include "runtime/runtime_camera_control.h"
#include "editor_ui/ui_backend.h"

namespace kpengine::editor::scene
{
    CameraSettingsView::CameraSettingsView(
        runtime::ISceneCameraControlSink *camera_control_sink) noexcept
        : camera_control_sink_(camera_control_sink)
    {
    }

    void CameraSettingsView::Draw(ui::UiContext &context)
    {
        if (camera_control_sink_ == nullptr)
        {
            context.Text("Camera control unavailable", ui::UiTextRole::Muted);
            return;
        }

        if (!initialized_)
        {
            move_speed_ = camera_control_sink_->GetSceneCameraMoveSpeed();
            initialized_ = true;
        }

        context.Text("Applies to free camera movement", ui::UiTextRole::Muted);
        const auto edit = context.NumericInput<double>(
            {.id = "scene.camera.move_speed", .label = "Move Speed",
             .unit = "units/s"},
            static_cast<double>(move_speed_),
            static_cast<double>(runtime::kMinimumSceneCameraMoveSpeed),
            static_cast<double>(runtime::kMaximumSceneCameraMoveSpeed), 1.0);
        if (edit.changed)
        {
            move_speed_ = static_cast<float>(edit.value);
            camera_control_sink_->SetSceneCameraMoveSpeed(move_speed_);
        }

        context.SameLine();
        context.Text("units/s", ui::UiTextRole::Muted);
        context.SameLine();
        if (context.Button({.id = "scene.camera.reset_speed", .label = "Reset"}).activated)
        {
            move_speed_ = runtime::kDefaultSceneCameraMoveSpeed;
            camera_control_sink_->SetSceneCameraMoveSpeed(move_speed_);
        }
    }
}
