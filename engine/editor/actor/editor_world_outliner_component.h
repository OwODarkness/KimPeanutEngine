#ifndef KPENGINE_EDITOR_ACTOR_EDITOR_WORLD_OUTLINER_COMPONENT_H
#define KPENGINE_EDITOR_ACTOR_EDITOR_WORLD_OUTLINER_COMPONENT_H

#include "editor/ui/component/editor_panel_content.h"
#include "runtime/gameplay/editor/actor_outliner_view.h"

namespace kpengine::editor
{
    class EditorWorldOutlinerComponent final : public EditorPanelContent
    {
    public:
        explicit EditorWorldOutlinerComponent(ActorEditorModel &model);

        void DrawContent(ui::UiContext &context) override;

    private:
        gameplay::editor::ActorOutlinerView view_;
    };
}

#endif
