#ifndef KPENGINE_RUNTIME_GAMEPLAY_EDITOR_ACTOR_OUTLINER_VIEW_H
#define KPENGINE_RUNTIME_GAMEPLAY_EDITOR_ACTOR_OUTLINER_VIEW_H

namespace kpengine::editor
{
    class ActorEditorModel;
    namespace ui { class UiContext; }
}

namespace kpengine::gameplay::editor
{
    class ActorOutlinerView final
    {
    public:
        explicit ActorOutlinerView(::kpengine::editor::ActorEditorModel &model) noexcept;
        void Draw(::kpengine::editor::ui::UiContext &context);

    private:
        ::kpengine::editor::ActorEditorModel &model_;
    };
}

#endif
