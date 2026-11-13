#include "editor/actor/editor_world_outliner_component.h"

namespace kpengine::editor
{
    EditorWorldOutlinerComponent::EditorWorldOutlinerComponent(ActorEditorModel &model)
        : view_(model)
    {
    }

    void EditorWorldOutlinerComponent::DrawContent(ui::UiContext &context)
    {
        view_.Draw(context);
    }
}
