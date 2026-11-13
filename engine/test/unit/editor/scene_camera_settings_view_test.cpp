#include "editor/scene/scene_camera_settings_view.h"

#include <algorithm>
#include <memory>

#include <gtest/gtest.h>

#include "editor_ui/ui_recording_backend.h"
#include "editor_ui/ui_session.h"
#include "runtime/runtime_camera_control.h"

namespace kpengine::editor::scene
{
    namespace
    {
        class CameraControlSink final : public runtime::ISceneCameraControlSink
        {
        public:
            void SetSceneCameraControlCaptured(bool) override {}
            float GetSceneCameraMoveSpeed() const noexcept override { return move_speed; }
            void SetSceneCameraMoveSpeed(const float speed) override { move_speed = speed; }

            float move_speed = 42.0F;
        };
    }

    TEST(CameraSettingsViewTest, PublishesSceneSpecificControlAndConstraints)
    {
        auto backend = std::make_unique<ui::UiRecordingBackend>();
        auto *const recording = backend.get();
        ui::UiSession session(std::move(backend));
        ASSERT_TRUE(session.Initialize({}));
        ASSERT_TRUE(session.BeginFrame({}));
        ASSERT_TRUE(session.Context().BeginWindow({
            .id = ui::StableUiNodeId("scene.camera.settings.test"),
            .role = ui::UiRole::Window,
            .label = "Camera Settings"}));

        CameraControlSink sink;
        CameraSettingsView view(&sink);
        view.Draw(session.Context());
        session.Context().EndWindow();
        ASSERT_TRUE(session.EndFrame().complete);

        const auto control = std::find_if(recording->Operations().begin(),
            recording->Operations().end(), [](const ui::UiOperation &operation)
            {
                return operation.kind == ui::UiOperation::Kind::Control &&
                    operation.control.id == ui::StableUiNodeId("scene.camera.move_speed");
            });
        ASSERT_NE(control, recording->Operations().end());
        EXPECT_EQ(control->control.role, ui::UiRole::NumericInput);
        EXPECT_EQ(std::get<double>(control->control.value), 42.0);
        EXPECT_EQ(std::get<double>(*control->control.minimum), 0.0);
        EXPECT_EQ(std::get<double>(*control->control.maximum), 10000.0);
        session.Shutdown();
    }
}
