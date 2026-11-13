#ifndef KPENGINE_EDITOR_PROFILE_BAR_H
#define KPENGINE_EDITOR_PROFILE_BAR_H

#include <memory>
#include <vector>
#include "editor/ui/component/editor_ui_component.h"
#include "editor/ui/component/editor_layout_participant.h"

namespace kpengine::editor
{
    class EditorMetric;

    // Bottom status bar: samples a list of injected metrics and draws them in one row.
    // Decoupled from the engine/OS — it only ever talks to EditorMetric.
    class EditorProfileBarComponent : public EditorUIComponent, public EditorLayoutParticipant
    {
    public:
        explicit EditorProfileBarComponent(std::vector<std::unique_ptr<EditorMetric>> metrics);

        void Render() override;
        void RenderWithContext(ui::UiContext &context) override;

        // The bar occupies the bottom strip of the layout with a stable logical height.
        static float MeasurePreferredHeightPx() noexcept;

        std::optional<EditorLayoutSlot> GetLayoutSlot() const noexcept override;
        void ApplyLayout(std::optional<EditorRect> rect) noexcept override;

    private:
        std::vector<std::unique_ptr<EditorMetric>> metrics_;
        std::optional<EditorRect> layout_rect_;
    };
}

#endif // KPENGINE_EDITOR_PROFILE_BAR_H
