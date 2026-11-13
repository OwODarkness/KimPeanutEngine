#ifndef KPENGINE_EDITOR_ACTOR_EDITOR_ACTOR_INSPECTOR_COMPONENT_H
#define KPENGINE_EDITOR_ACTOR_EDITOR_ACTOR_INSPECTOR_COMPONENT_H

#include "runtime/gameplay/editor/actor_editor_model.h"
#include "runtime/gameplay/editor/actor_inspector_view.h"
#include "editor/ui/component/editor_panel_content.h"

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
    }
}

namespace kpengine::editor
{
    class EditorActorInspectorComponent final : public EditorPanelContent
    {
    public:
        EditorActorInspectorComponent(ActorEditorModel &model,
                                      WindowSystem *window_system,
                                      input::InputSystem *input_system,
                                      runtime::ISceneCameraControlSink *camera_control_sink);
        ~EditorActorInspectorComponent() override;

        void DrawContent(ui::UiContext &context) override;

    private:
        void Update(bool visible) override;
        void UpdateValueMouseCapture(bool transform_drag_active);
        void ReleaseValueMouseCapture();

        gameplay::editor::ActorInspectorView view_;
        WindowSystem *window_system_ = nullptr;
        input::InputSystem *input_system_ = nullptr;
        runtime::ISceneCameraControlSink *camera_control_sink_ = nullptr;
        bool value_mouse_captured_ = false;
    };
}

#endif
