#include "editor/ui/component/console_shader_lab.h"

#include <algorithm>
#include <array>
#include <format>
#include <span>

#include <nlohmann/json.hpp>

#include "editor_ui/ui_backend.h"

namespace kpengine::editor
{
    namespace
    {
        using Entry = render::ShaderLabExperimentSummary;
        using Role = ui::UiTextRole;
        using Json = nlohmann::json;

        struct Outcome
        {
            std::string_view text;
            Role role;
        };

        Outcome Status(const Entry &entry)
        {
            if (!entry.terminal) return {"Running", Role::Accent};
            if (entry.state == "cancelled") return {"Cancelled", Role::Muted};
            if (entry.state == "failed" || entry.verdict == "invalid_experiment")
                return {"Failed", Role::Error};
            if (entry.verdict == "inconclusive") return {"No verdict", Role::Warning};
            if (entry.verdict == "quality_tradeoff_requires_live_review")
                return {"Review", Role::Warning};
            if (entry.has_passed)
                return entry.passed ? Outcome{"Passed", Role::Success} : Outcome{"Failed", Role::Error};
            return {"Done", Role::Muted};
        }

        std::string Subject(const Entry &entry)
        {
            if (!entry.case_id.empty()) return entry.case_id;
            if (!entry.candidate.empty()) return entry.candidate + " / " + entry.policy;
            return entry.operation;
        }

        std::string Running(const render::ShaderLabProgress &progress)
        {
            std::string line = progress.phase;
            std::replace(line.begin(), line.end(), '_', ' ');
            if (!progress.arm.empty()) line += progress.arm == "a" ? "   A" : "   B";
            if (progress.steps) line += std::format("  {}/{}", progress.step, progress.steps);
            if (progress.measured_total)
            {
                const auto count = progress.measured + progress.warmup;
                const auto total = progress.warmup_total + progress.measured_total;
                const auto filled = std::min(20U, count * 20U / total);
                line += "   [" + std::string(filled, '=') + std::string(20 - filled, '.') + "]";
                line += std::format("   Warmup {}/{}   Samples {}/{}", progress.warmup,
                    progress.warmup_total, progress.measured, progress.measured_total);
            }
            return line;
        }

        std::string Channel(const Json &texel)
        {
            const auto &r = texel.at(0);
            return r.is_number() ? std::format("{:.5f}", r.get<double>()) : r.dump();
        }
    }

    void ConsoleShaderLab::ReadEvidence(const Entry &entry)
    {
        if (entry.report_json == report_) return;
        report_ = entry.report_json;
        copied_ = false;
        result_.clear();
        detail_.clear();
        if (!report_) return;
        const auto report = Json::parse(*report_, nullptr, false);
        if (!report.is_object()) return;
        try
        {
            if (report.contains("steps") && !report.at("steps").empty())
            {
                const auto &steps = report.at("steps");
                const auto &last = steps.back();
                const auto passed = std::count_if(steps.begin(), steps.end(),
                    [](const Json &step) { return step.value("passed", false); });
                result_ = std::format("{} / {} checks passed", passed, steps.size());
                const auto control = last.contains("confidence") ?
                    "confidence " + last.at("confidence").dump() : last.value("control", "");
                detail_ = std::format("{}   R {}   expected {}", control,
                    Channel(last.at("actual")), Channel(last.at("expected")));
            }
            else if (report.contains("error"))
            {
                const auto &error = report.at("error");
                result_ = std::format("{}   {} pixels changed   max error {} codes",
                    report.value("quality", "") == "exact" ? "Exact" : "Review image quality",
                    error.at("changed").dump(), error.at("max_code").dump());
                const auto &a = report.at("a").at("gpu_p50_ms");
                const auto &b = report.at("b").at("gpu_p50_ms");
                if (a.is_number() && b.is_number())
                {
                    auto performance = report.value("performance", "");
                    std::replace(performance.begin(), performance.end(), '_', ' ');
                    detail_ = std::format("GPU p50   A {:.3f} ms   B {:.3f} ms   {}",
                        a.get<double>(), b.get<double>(), performance);
                }
                else detail_ = "GPU timing unavailable";
            }
            else if (report.contains("irradiance"))
            {
                result_ = std::format("ROI mean   source {:.4f}   irradiance {:.4f}",
                    report.at("source").at("mean").get<double>(),
                    report.at("irradiance").at("mean").get<double>());
            }
            else if (report.contains("extent"))
            {
                const auto &extent = report.at("extent");
                result_ = std::format("Frame {}   {} x {}", report.at("capture_frame").dump(),
                                      extent.at(0).dump(), extent.at(1).dump());
            }
        }
        catch (const Json::exception &)
        {
            detail_ = "Partial results available in JSON";
        }
    }

    void ConsoleShaderLab::Draw(ui::UiContext &context, const render::ShaderLabProgress &progress)
    {
        if (!progress.history || progress.history->empty())
        {
            context.Text("Listening for Shader Lab runs", Role::Accent);
            context.WrappedText("Run a shader test from the CLI or an agent to see its progress here.");
            context.WrappedText("render.lab.run case_id=gi.compose.confidence");
            return;
        }
        const auto &history = *progress.history;
        const auto pinned = std::find_if(history.begin(), history.end(),
            [&](const Entry &entry) { return entry.experiment == pinned_; });
        if (pinned == history.end()) pinned_ = 0;
        const auto &entry = pinned_ ? *pinned : history.back();
        ReadEvidence(entry);
        const float width = context.AvailableContent().x;
        if (pinned_)
        {
            if (context.Button({.id = "console.lab.follow", .label = "Follow"}).activated) pinned_ = 0;
            context.SameLine();
        }
        if (report_)
        {
            if (context.Button({.id = "console.lab.copy", .label = copied_ ? "Copied" : "Copy JSON"}).activated)
            {
                context.SetClipboardText(*report_);
                copied_ = true;
            }
            context.SameLine();
        }
        const auto status = Status(entry);
        context.Text(std::format("#{}  {}", entry.experiment, status.text), status.role);
        if (width > 460.0F)
        {
            context.SameLine();
            context.Text(entry.initiator, Role::Accent);
            if (width > 610.0F)
            {
                context.SameLine();
                context.Text(Subject(entry));
            }
        }
        if (width <= 610.0F) context.WrappedText(Subject(entry));
        if (!entry.terminal) context.WrappedText(Running(progress));
        else if (!entry.reason.empty()) context.WrappedText(entry.reason);
        else if (!result_.empty()) context.WrappedText(result_);
        if (!detail_.empty()) context.WrappedText(detail_);

        using Column = ui::UiTableColumn;
        const std::array columns{Column{"Run", 45}, Column{"From", 68}, Column{"Status", 92},
                                 Column{"Test / operation"}, Column{"Fixture", 66}, Column{"Wall ms", 78}};
        const auto fields = width >= 600 ? 6U : width >= 335 ? 4U : 3U;
        context.Table("console.lab.runs", std::span{columns}.first(fields),
                      std::max(48.0F, context.AvailableContent().y), true, [&]
        {
            for (auto it = history.rbegin(); it != history.rend(); ++it)
            {
                const auto number = std::to_string(it->experiment);
                const auto label = "#" + number;
                const auto subject = Subject(*it);
                context.TableRow("console.lab.row." + number, false, subject);
                context.TableColumn();
                const auto id = "console.lab.run." + number;
                ui::UiControlDescriptor control;
                control.id = id;
                control.label = label;
                control.description = subject;
                control.span_row = true;
                if (context.Selectable(control, it->experiment == entry.experiment).activated)
                    pinned_ = it->experiment;
                context.TableColumn();
                context.Text(it->initiator, it->initiator == "agent" ? Role::Accent : Role::Muted);
                context.TableColumn();
                const auto state = Status(*it);
                context.Text(state.text, state.role);
                if (fields < 4) continue;
                context.TableColumn();
                context.Text(subject);
                if (fields < 6) continue;
                context.TableColumn();
                context.Text(it->fixture ? "#" + std::to_string(it->fixture) : "-", Role::Muted);
                context.TableColumn();
                context.Text(it->terminal ? std::format("{:.1f}", it->elapsed_ms) : "...", Role::Muted);
            }
        });
    }
}
