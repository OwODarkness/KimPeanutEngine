#include "editor/profile/editor_profile_bar.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#include <string>
#include <utility>

#include "editor_ui/ui_plot.h"
#include "editor_ui/ui_backend.h"
#include "editor/profile/editor_metric.h"

namespace kpengine::editor
{
    namespace
    {
        constexpr float kPreferredHeight = 44.0F;
        constexpr float kSparklineWidth = 64.0F;
        constexpr float kSparklineHeight = 20.0F;
        constexpr float kCellPaddingAllowance = 16.0F;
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

        if (metrics_.empty()) return;
        std::vector<float> widths;
        float with_plots = 0.0F;
        std::size_t plot_count = 0;
        for (const auto &metric : metrics_)
        {
            const float text_width = static_cast<float>(std::strlen(metric->Name())) * 7.0F + metric->ValueWidthPx() + 20.0F;
            widths.push_back(text_width);
            with_plots += text_width + (metric->HasPlot() ? kSparklineWidth + 8.0F : 0.0F);
            if (metric->HasPlot()) ++plot_count;
        }
        const bool plots = with_plots + (metrics_.size() + plot_count) * kCellPaddingAllowance <= area.width;
        const float without_plots = std::accumulate(widths.begin(), widths.end(), 0.0F) + metrics_.size() * kCellPaddingAllowance;
        const auto column_count = without_plots > area.width ? (metrics_.size() + 1) / 2 : metrics_.size();
        std::vector<ui::UiTableColumn> columns;
        if (plots)
        {
            for (std::size_t index = 0; index < metrics_.size(); ++index)
            {
                columns.push_back({{}, widths[index]});
                if (metrics_[index]->HasPlot()) columns.push_back({{}, kSparklineWidth});
            }
        }
        else
        {
            columns.resize(column_count);
            for (std::size_t index = 0; index < metrics_.size(); ++index)
                columns[index % column_count].width = std::max(columns[index % column_count].width, widths[index]);
        }
        const float total_width = std::accumulate(columns.begin(), columns.end(), 0.0F,
            [](float total, const ui::UiTableColumn &column) { return total + column.width; });
        const float content_width = std::max(1.0F, area.width - columns.size() * kCellPaddingAllowance);
        if (total_width > content_width) for (auto &column : columns) column.width *= content_width / total_width;
        // Cell allocation depends on the viewport and metric contract, never sampled text.
        context.Table("editor.profile.metrics", columns, 0.0F, false, [&] {
            for (std::size_t index = 0; index < metrics_.size(); ++index)
            {
                if (index % column_count == 0) context.TableRow();
                context.TableColumn();
                EditorMetric &metric = *metrics_[index];
                const std::string value = metric.Sample();
                context.Text(metric.Name(), ui::UiTextRole::Muted);
                context.SameLine();
                context.Text(value);

                if (!plots || !metric.HasPlot()) continue;
                context.TableColumn();
                if (metric.History().size() < 2) continue;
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
        });
    }
}
