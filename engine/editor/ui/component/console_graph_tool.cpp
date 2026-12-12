#include "editor/ui/component/console_graph_tool.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <optional>
#include <span>
#include <string_view>

#include "editor_ui/ui_backend.h"
#include "render/render_graph/render_graph_observation.h"

namespace kpengine::editor
{
    namespace
    {
        using Role = ui::UiTextRole;
        using Column = ui::UiTableColumn;
        using Frame = render::RenderGraphObservationFrame;
        constexpr std::size_t kRows = 32;
        constexpr float kWide = 640.0F;

        std::string Time(std::optional<double> ms)
        {
            if (!ms) return "-";
            char text[32]{};
            std::snprintf(text, sizeof(text), "%.3f", *ms);
            return text;
        }

        std::string Extent(uint32_t width, uint32_t height)
        {
            return std::to_string(width) + "x" + std::to_string(height);
        }

        void Cell(ui::UiContext &context, std::string_view text, Role role = Role::Primary)
        {
            context.TableColumn();
            context.Text(text, role);
        }

        void Outcome(ui::UiContext &context, const render::GraphPassObservation &sample)
        {
            using State = render::RenderGraphPassOutcome;
            Cell(context, render::RenderGraphPassOutcomeName(sample.outcome),
                 sample.outcome == State::Failed ? Role::Error :
                 sample.outcome == State::Executed ? Role::Muted : Role::Warning);
        }

        const char *LinkKind(render::RenderGraphDependencyKind kind)
        {
            using Kind = render::RenderGraphDependencyKind;
            switch (kind)
            {
            case Kind::ContentRead: return "Read";
            case Kind::PreservingWrite: return "Preserve";
            case Kind::SuccessPrerequisite: return "Require";
            case Kind::StorageOrder: return "Order";
            }
            return "-";
        }

        void DrawLink(ui::UiContext &context, const Frame &frame,
                      const render::GraphObservationDependency &edge, bool wide)
        {
            Cell(context, LinkKind(edge.kind), Role::Accent);
            const auto index = static_cast<std::size_t>(edge.producer_token) - 1;
            const auto &passes = frame.catalog->passes;
            const bool known = index < passes.size() && passes[index].token == edge.producer_token;
            context.TableColumn();
            context.WrappedText(known ? passes[index].instance_id : "Unknown producer");
            Cell(context, edge.resource_id.empty() ? "-" : edge.resource_id, Role::Muted);
            if (!wide) return;
            if (known && index < frame.passes.size()) Outcome(context, frame.passes[index]);
            else Cell(context, "-", Role::Muted);
        }

        void DrawResource(ui::UiContext &context, const Frame &frame,
                          const render::GraphObservationUse &use, bool wide)
        {
            const bool write = use.access == render::RenderGraphAccess::Write;
            Cell(context, write ? "Write" : "Read", write ? Role::Accent : Role::Primary);
            const auto &resources = frame.catalog->resources;
            const auto match = std::find_if(resources.begin(), resources.end(),
                [&](const auto &resource) { return resource.id == use.resource_id; });
            context.TableColumn();
            context.WrappedText(match == resources.end() ? "-" : match->name);
            Cell(context, use.resource_id, Role::Muted);
            if (!wide) return;
            const auto index = static_cast<std::size_t>(match - resources.begin());
            if (match == resources.end() || index >= frame.resources.size() ||
                frame.resources[index].id != use.resource_id)
            {
                Cell(context, "-", Role::Muted);
                Cell(context, "-", Role::Muted);
                return;
            }
            const auto &bound = frame.resources[index];
            Cell(context, bound.width ? Extent(bound.width, bound.height) : "-");
            Cell(context, bound.physical_group ? std::to_string(bound.physical_group) :
                          bound.bound ? "Bound" : "Unbound", bound.bound ? Role::Muted : Role::Warning);
        }
    }

    void ConsoleGraphTool::Draw(ui::UiContext &context, std::shared_ptr<const Frame> frame)
    {
        if (held_ || (frame && frame->catalog))
        {
            if (context.Button({.id = "console.graph.hold", .label = held_ ? "Resume" : "Hold",
                                .description = "Keep this observation while rendering continues"}).activated)
                held_ = held_ ? nullptr : frame;
            if (held_) frame = held_;
            context.SameLine();
        }
        if (!frame || !frame->catalog)
        {
            context.Text("Waiting for a scene render graph.", Role::Muted);
            return;
        }
        if (!selected_pass_.empty())
        {
            if (context.Button({.id = "console.graph.back", .label = "Back"}).activated)
                selected_pass_.clear();
            context.SameLine();
        }
        if (selected_pass_.empty()) DrawRanking(context, *frame);
        else DrawPass(context, *frame);
    }

    void ConsoleGraphTool::DrawRanking(ui::UiContext &context, const Frame &frame)
    {
        const auto &passes = frame.catalog->passes;
        ranking_.clear();
        bool has_gpu = false;
        for (std::size_t i = 0; i < std::min(passes.size(), frame.passes.size()); ++i)
        {
            if (!passes[i].enabled || !passes[i].live || passes[i].token != frame.passes[i].token) continue;
            ranking_.push_back(i);
            has_gpu |= frame.passes[i].gpu_time_ms.has_value();
        }
        if (ranking_.empty())
        {
            context.Text(frame.diagnostic.empty() ? "No live pass observations." : frame.diagnostic,
                         frame.frame_succeeded ? Role::Muted : Role::Warning);
            return;
        }
        if (context.Button({.id = "console.graph.sort", .label = cpu_first_ || !has_gpu ? "CPU first" : "GPU first",
                            .description = "Switch between CPU and GPU ranking", .enabled = has_gpu,
                            .disabled_reason = has_gpu ? "" : "GPU timing unavailable"}).activated)
            cpu_first_ = !cpu_first_;
        const bool by_gpu = has_gpu && !cpu_first_;
        const auto count = std::min(kRows, ranking_.size());
        const auto cost = [&](std::size_t index)
        {
            const auto &sample = frame.passes[index];
            return by_gpu ? sample.gpu_time_ms : sample.cpu_time_ms;
        };
        std::partial_sort(ranking_.begin(), ranking_.begin() + count, ranking_.end(),
            [&](auto a, auto b) { return cost(a) == cost(b) ? a < b : cost(a) > cost(b); });

        context.SameLine();
        if (!frame.frame_succeeded)
            context.Text("Frame failed " + frame.failure_stage, Role::Error);
        else if (!frame.gpu_scope_sum_ms)
            context.Text("GPU " + frame.gpu_coverage, Role::Warning);
        else
            context.Text("GPU scopes " + Time(frame.gpu_scope_sum_ms) + " ms", Role::Accent);
        if (context.AvailableContent().x >= kWide)
        {
            context.SameLine();
            context.Text("CPU scopes " + Time(frame.cpu_scope_sum_ms) + " ms    #" +
                         std::to_string(frame.cpu_frame) + "   " + frame.graphics_api + "   " +
                         Extent(frame.viewport_width, frame.viewport_height), Role::Muted);
        }
        const auto space = context.AvailableContent();
        const std::string heading = "Pass   " + std::to_string(count) + "/" + std::to_string(ranking_.size());
        const std::array columns{Column{heading}, Column{"GPU ms", 62}, Column{"CPU ms", 62},
                                 Column{"Draws", 52}, Column{"Links", 44}, Column{"Uses", 44}, Column{"State", 124}};
        const auto fields = space.x >= kWide ? 7U : space.x >= 420 ? 4U : 3U;
        context.Table("console.graph.passes", std::span{columns}.first(fields),
                      std::max(space.y, 48.0F), true, [&]
        {
            for (std::size_t row = 0; row < count; ++row)
            {
                const auto index = ranking_[row];
                const auto &pass = passes[index];
                const auto &sample = frame.passes[index];
                const auto id = "console.graph.pass." + pass.instance_id;
                context.TableRow("console.graph.row." + pass.instance_id, false, pass.instance_id);
                context.TableColumn();
                ui::UiControlDescriptor control;
                control.id = id;
                control.label = pass.instance_id;
                control.description = pass.name;
                control.span_row = true;
                if (context.Selectable(control, false).activated)
                {
                    selected_pass_ = pass.instance_id;
                    show_links_ = pass.uses.empty();
                    detail_offset_ = 0;
                }
                Cell(context, Time(sample.gpu_time_ms), by_gpu ? Role::Accent : Role::Muted);
                Cell(context, Time(sample.cpu_time_ms), by_gpu ? Role::Muted : Role::Accent);
                if (fields >= 4)
                    Cell(context, sample.work_available ? std::to_string(sample.work.draw_calls_emitted) : "-");
                if (fields == 7)
                {
                    Cell(context, std::to_string(pass.dependencies.size()));
                    Cell(context, std::to_string(pass.uses.size()));
                    Outcome(context, sample);
                }
            }
        }, "Live render passes");
    }

    void ConsoleGraphTool::DrawPass(ui::UiContext &context, const Frame &frame)
    {
        // Tokens can move when the live plan changes. Follow the instance ID.
        const auto *sample = render::FindGraphPass(frame, selected_pass_);
        if (!sample)
        {
            context.Text("Pass left the graph. Choose Back.", Role::Warning);
            return;
        }
        const auto &pass = frame.catalog->passes[static_cast<std::size_t>(sample - frame.passes.data())];
        if (!pass.enabled || !pass.live || pass.token != sample->token)
        {
            context.Text("Pass inactive. Choose Back.", Role::Warning);
            return;
        }
        if (context.Button({.id = "console.graph.view", .label = show_links_ ? "Resources" : "Dependencies"}).activated)
        {
            show_links_ = !show_links_;
            detail_offset_ = 0;
        }
        const auto count = show_links_ ? pass.dependencies.size() : pass.uses.size();
        if (detail_offset_ >= count) detail_offset_ = 0;
        if (count > kRows)
        {
            context.SameLine();
            if (context.Button({.id = "console.graph.next", .label = "Next page"}).activated)
                detail_offset_ = detail_offset_ + kRows < count ? detail_offset_ + kRows : 0;
        }
        if (context.AvailableContent().x >= kWide)
        {
            context.SameLine();
            context.Text(pass.instance_id, Role::Accent);
        }
        else context.WrappedText(pass.instance_id);
        if (!sample->diagnostic.empty()) context.WrappedText(sample->diagnostic);
        if (!count)
        {
            context.Text(show_links_ ? "No incoming dependencies." : "No declared resources.", Role::Muted);
            return;
        }
        constexpr std::array links{Column{"Link", 64}, Column{"Producer"}, Column{"Resource ID", 110}, Column{"State", 132}};
        constexpr std::array uses{Column{"Use", 48}, Column{"Resource"}, Column{"Resource ID", 110},
                                  Column{"Extent", 96}, Column{"Group", 74}};
        const auto space = context.AvailableContent();
        const bool wide = space.x >= kWide;
        const std::span<const Column> columns = show_links_ ? std::span<const Column>{links} : std::span<const Column>{uses};
        context.Table(show_links_ ? "console.graph.links" : "console.graph.uses", wide ? columns : columns.first(3),
                      std::max(space.y, 48.0F), true, [&]
        {
            for (auto i = detail_offset_; i < std::min(count, detail_offset_ + kRows); ++i)
            {
                context.TableRow();
                if (show_links_) DrawLink(context, frame, pass.dependencies[i], wide);
                else DrawResource(context, frame, pass.uses[i], wide);
            }
        });
    }
}
