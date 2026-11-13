#ifndef KPENGINE_RUNTIME_GAMEPLAY_EDITOR_ACTOR_INSPECTOR_VIEW_H
#define KPENGINE_RUNTIME_GAMEPLAY_EDITOR_ACTOR_INSPECTOR_VIEW_H

#include <string>
#include <unordered_map>

#include "actor_editor_model.h"

namespace kpengine::editor::ui { class UiContext; }

namespace kpengine::gameplay::editor
{
    std::string MakeActorInspectorPropertyControlId(
        gameplay::ActorHandle actor, gameplay::ComponentInstanceId component,
        reflection::ReflectionPropertyId property);

    class ActorInspectorView final
    {
    public:
        explicit ActorInspectorView(::kpengine::editor::ActorEditorModel &model) noexcept
            : model_(model) {}

        bool Draw(::kpengine::editor::ui::UiContext &context);

    private:
        using NumericDrafts = std::unordered_map<
            ::kpengine::editor::ActorEditorPropertyKey,
            ::kpengine::reflection::ReflectionValue,
            ::kpengine::editor::ActorEditorPropertyKeyHash>;

        ::kpengine::editor::ActorEditorModel &model_;
        NumericDrafts numeric_drafts_;
        std::optional<::kpengine::gameplay::ActorHandle> last_actor_;
    };
}

#endif
