#include "actor_outliner_view.h"
#include "actor_editor_model.h"
#include "ui_backend.h"

#include <string>

namespace kpengine::gameplay::editor
{
    ActorOutlinerView::ActorOutlinerView(
        ::kpengine::editor::ActorEditorModel &model) noexcept
        : model_(model)
    {
    }

    void ActorOutlinerView::Draw(::kpengine::editor::ui::UiContext &context)
    {
        const auto snapshot = model_.GetSnapshot();
        if (!snapshot)
        {
            context.Text("Gameplay snapshot unavailable",
                         ::kpengine::editor::ui::UiTextRole::Muted);
            return;
        }
        if (snapshot->truncated || snapshot->omitted.actors != 0)
        {
            context.Text("Snapshot truncated: " + std::to_string(snapshot->omitted.actors) +
                             " actors omitted",
                         ::kpengine::editor::ui::UiTextRole::Warning);
        }
        if (snapshot->actors.empty())
        {
            context.Text("No actors", ::kpengine::editor::ui::UiTextRole::Muted);
            return;
        }

        const std::optional<::kpengine::gameplay::ActorHandle> selection =
            model_.GetSelection();
        context.VirtualList("gameplay.outliner.actors", snapshot->actors.size(),
            22.0F, false,
            [this, &context, snapshot, selection](const ::kpengine::editor::ui::UiListRange range)
            {
                for (std::size_t index = range.first; index < range.last; ++index)
                {
                    const ::kpengine::gameplay::ActorEditorSnapshot &actor =
                        snapshot->actors[index];
                    const bool selected = selection.has_value() && *selection == actor.actor;
                    const std::string label = actor.display_name.empty()
                        ? "Actor" : actor.display_name;
                    const std::string stable_id = "gameplay.actor." +
                        std::to_string(actor.actor.id) + "." +
                        std::to_string(actor.actor.generation);
                    const std::string handle = std::to_string(actor.actor.id) + ":" +
                        std::to_string(actor.actor.generation);
                    const std::string description = "Actor handle " + handle;
                    const ::kpengine::editor::ui::UiControlDescriptor descriptor{
                        .id = stable_id,
                        .label = label,
                        .description = description};
                    if (context.Selectable(descriptor, selected).activated)
                        model_.SelectActor(actor.actor);
                    context.SameLine();
                    context.Text(handle, ::kpengine::editor::ui::UiTextRole::Muted);
                }
            });
    }
}
