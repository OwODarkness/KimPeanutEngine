#ifndef KPENGINE_EDITOR_SCENE_CAMERA_SETTINGS_VIEW_H
#define KPENGINE_EDITOR_SCENE_CAMERA_SETTINGS_VIEW_H

namespace kpengine::editor::ui { class UiContext; }
namespace kpengine::runtime { class ISceneCameraControlSink; }

namespace kpengine::editor::scene
{
    class CameraSettingsView final
    {
    public:
        explicit CameraSettingsView(runtime::ISceneCameraControlSink *camera_control_sink) noexcept;
        CameraSettingsView(const CameraSettingsView &) = delete;
        CameraSettingsView &operator=(const CameraSettingsView &) = delete;

        void Draw(ui::UiContext &context);

    private:
        // Borrowed from application composition; it must outlive this view.
        runtime::ISceneCameraControlSink *camera_control_sink_ = nullptr;
        float move_speed_ = 0.0F;
        bool initialized_ = false;
    };
}

#endif
