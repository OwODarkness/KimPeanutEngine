#include "editor/profile/editor_profile_bar.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "editor_ui/ui_plot.h"
#include "editor_ui/ui_backend.h"
#include "editor/profile/editor_metric.h"

namespace kpengine::editor
{
    namespace
    {
        constexpr float kPreferredHeight = 36.0F;
        constexpr float kSparklineWidth = 64.0F;
        constexpr float kSparklineHeight = 20.0F;
    }

    EditorProfileBarComponent::EditorProfileBarComponent(
        std::vector<std::unique_ptr<EditorMetric>> metrics)
        : metrics_(std::move(metrics))
    {
    }

    float EditorProfileBarComponent::MeasurePreferredHeightPx() noexcept
    {
        return kPreferredHeight;
    }

    std::optional<EditorLayoutSlot> EditorProfileBarComponent::GetLayoutSlot() const noexcept
    {
        return EditorLayoutSlot::ProfileBar;
    }

    void EditorProfileBarComponent::ApplyLayout(std::optional<EditorRect> rect) noexcept
    {
        layout_rect_ = rect;
    }

    void EditorProfileBarComponent::Render()
    {
        // Production EditorUI submits components through RenderWithContext.
    }

    void EditorProfileBarComponent::RenderWithContext(ui::UiContext &context)
    {
        const ui::UiViewportInfo &viewport = context.Viewport();
        const EditorRect area = layout_rect_
            ? SnapEdgesToPixels(*layout_rect_)
            : EditorRect{viewport.logical_origin.x,
                viewport.logical_origin.y + viewport.logical_extent.y - kPreferredHeight,
                viewport.logical_extent.x, kPreferredHeight};
        auto window = context.Window({.id = "editor.profile_bar", .label = "Status",
            .fixed_geometry = true, .window_no_title_bar = true,
            .window_no_collapse = true, .window_no_saved_settings = true,
            .window_no_bring_to_front = true, .window_padding_zero = true},
            {area.x, area.y}, {area.width, area.height});
        if (!window.ContentVisible()) return;

        for (std::size_t index = 0; index < metrics_.size(); ++index)
        {
            EditorMetric &metric = *metrics_[index];
            const std::string value = metric.Sample();
            if (index > 0) context.SameLine();
            context.Text(metric.Name(), ui::UiTextRole::Muted);
            context.SameLine();
            context.Text(value);

            if (!metric.HasPlot() || metric.History().size() < 2) continue;
            std::vector<ui::UiPlotPoint> points;
            points.reserve(metric.History().size());
            for (const float sample : metric.History())
                if (std::isfinite(sample))
                    points.push_back({static_cast<double>(points.size()), sample});
            if (points.size() < 2) continue;

            const auto [minimum, maximum] = std::minmax_element(points.begin(), points.end(),
                [](const ui::UiPlotPoint &left, const ui::UiPlotPoint &right)
                { return left.y < right.y; });
            double low = minimum->y;
            double high = maximum->y;
            if (low == high)
            {
                low -= 0.5;
                high += 0.5;
            }
            const ui::UiPlotSeries series{.label = metric.Name(), .points = points,
                .color = {0.52F, 0.72F, 0.82F, 1.0F}, .thickness = 1.2F};
            ui::UiPlotStyle style{};
            style.background.a = 0.0F;
            style.border.a = 0.0F;
            style.left_margin = style.top_margin = 0.0F;
            style.right_margin = style.bottom_margin = 0.0F;
            style.draw_grid = false;
            style.draw_axes = false;
            context.SameLine();
            (void)ui::Plot(context, {.control = {
                .id = "editor.profile.metric." + std::to_string(index),
                .label = "Metric history", .description = metric.Name()},
                .size = {kSparklineWidth, kSparklineHeight},
                .x_axis = {.minimum = 0.0,
                    .maximum = static_cast<double>(points.size() - 1),
                    .semantic_label = "Sample"},
                .y_axis = {.minimum = low, .maximum = high,
                    .semantic_label = metric.Name()},
                .series = std::span<const ui::UiPlotSeries>{&series, 1},
                .style = style});
        }
    }
}
