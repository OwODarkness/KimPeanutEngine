#include "editor/startup/startup_profiler_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "editor_ui/ui_backend.h"
#include "runtime/platform/memory_stats_sampler.h"

namespace kpengine::editor::startup
{
    namespace
    {
        const char *StartupPhaseLabel(const runtime::StartupPhase phase) noexcept
        {
            switch (phase)
            {
            case runtime::StartupPhase::Cold: return "Starting";
            case runtime::StartupPhase::PresentationStarting: return "Starting presentation";
            case runtime::StartupPhase::PresentationReady: return "Presentation ready";
            case runtime::StartupPhase::LoadingAssets: return "Loading assets";
            case runtime::StartupPhase::PreparingCpuArtifacts: return "Preparing CPU artifacts";
            case runtime::StartupPhase::PromotingSceneRenderer: return "Promoting scene renderer";
            case runtime::StartupPhase::InstantiatingLevel: return "Instantiating level";
            case runtime::StartupPhase::ActivatingApplicationPresentation: return "Activating application presentation";
            case runtime::StartupPhase::Ready: return "Ready";
            case runtime::StartupPhase::Closing: return "Closing engine";
            case runtime::StartupPhase::Failed: return "Startup failed";
            case runtime::StartupPhase::Cancelled: return "Startup cancelled";
            case runtime::StartupPhase::RolledBack: return "Startup rolled back";
            }
            return "Starting";
        }

        std::string AssetTypeLabel(const asset::AssetType type)
        {
            switch (type)
            {
            case asset::AssetType::Undefined: return "Undefined";
            case asset::AssetType::KPAT_Model: return "Model";
            case asset::AssetType::KPAT_Texture: return "Texture";
            case asset::AssetType::KPAT_Audio: return "Audio";
            case asset::AssetType::KPAT_Shader: return "Shader";
            case asset::AssetType::KPAT_ShaderProgram: return "ShaderProgram";
            case asset::AssetType::KPAT_Mesh: return "Mesh";
            case asset::AssetType::KPAT_Material: return "Material";
            case asset::AssetType::KPAT_Level: return "Level";
            }
            char custom[32]{};
            std::snprintf(custom, sizeof(custom), "Custom(0x%04X)",
                          static_cast<unsigned int>(static_cast<std::uint16_t>(type)));
            return custom;
        }

        std::string FormatMilliseconds(const std::uint64_t microseconds)
        {
            char value[32]{};
            const double milliseconds = static_cast<double>(microseconds) / 1000.0;
            if (milliseconds >= 1000.0)
                std::snprintf(value, sizeof(value), "%.3f s", milliseconds / 1000.0);
            else
                std::snprintf(value, sizeof(value), "%.3f ms", milliseconds);
            return value;
        }

        std::string FormatBytes(const std::uint64_t bytes)
        {
            constexpr double kilobyte = 1024.0;
            constexpr double megabyte = kilobyte * 1024.0;
            constexpr double gigabyte = megabyte * 1024.0;
            char value[32]{};
            if (bytes >= static_cast<std::uint64_t>(gigabyte))
                std::snprintf(value, sizeof(value), "%.2f GiB", static_cast<double>(bytes) / gigabyte);
            else if (bytes >= static_cast<std::uint64_t>(megabyte))
                std::snprintf(value, sizeof(value), "%.2f MiB", static_cast<double>(bytes) / megabyte);
            else if (bytes >= static_cast<std::uint64_t>(kilobyte))
                std::snprintf(value, sizeof(value), "%.2f KiB", static_cast<double>(bytes) / kilobyte);
            else
                std::snprintf(value, sizeof(value), "%llu B", static_cast<unsigned long long>(bytes));
            return value;
        }

        const char *BuildConfiguration() noexcept
        {
#if defined(KPENGINE_BUILD_CONFIGURATION_DEBUG)
            return "Debug";
#elif defined(KPENGINE_BUILD_CONFIGURATION_RELWITHDEBINFO)
            return "RelWithDebInfo";
#elif defined(KPENGINE_BUILD_CONFIGURATION_RELEASE)
            return "Release";
#elif defined(KPENGINE_BUILD_CONFIGURATION_MINSIZEREL)
            return "MinSizeRel";
#elif defined(_DEBUG)
            return "Debug (compiler default)";
#else
            return "Unknown";
#endif
        }

        std::uint64_t OperationBytes(const asset::AssetLoadObservation &operation) noexcept
        {
            return operation.size_cost.source_file_bytes.value_or(0) +
                   operation.size_cost.decoded_payload_bytes.value_or(0);
        }

        bool LessOperation(const asset::AssetLoadObservation *left,
                           const asset::AssetLoadObservation *right,
                           const StartupProfilerSortMode mode) noexcept
        {
            switch (mode)
            {
            case StartupProfilerSortMode::Completion:
                return left->completion_index < right->completion_index;
            case StartupProfilerSortMode::TotalTime:
                if (left->timing.inclusive_elapsed_us != right->timing.inclusive_elapsed_us)
                    return left->timing.inclusive_elapsed_us > right->timing.inclusive_elapsed_us;
                break;
            case StartupProfilerSortMode::SourceTime:
                if (left->timing.source_load_us != right->timing.source_load_us)
                    return left->timing.source_load_us > right->timing.source_load_us;
                break;
            case StartupProfilerSortMode::Memory:
                if (OperationBytes(*left) != OperationBytes(*right))
                    return OperationBytes(*left) > OperationBytes(*right);
                break;
            }
            return left->completion_index < right->completion_index;
        }

        void DrawSortButton(ui::UiContext &context, const std::string_view id,
                            const std::string_view label, const StartupProfilerSortMode mode,
                            StartupProfilerSortMode &selected)
        {
            if (context.Button({.id = id, .label = label}).activated)
                selected = mode;
        }
    }

    StartupProfilerView::StartupProfilerView(
        std::function<runtime::StartupSnapshot()> snapshot_source,
        MemoryStatsSampler *memory_sampler)
        : snapshot_source_(std::move(snapshot_source)), memory_sampler_(memory_sampler)
    {
    }

    void StartupProfilerView::Draw(ui::UiContext &context)
    {
        last_snapshot_ = snapshot_source_ ? snapshot_source_() : runtime::StartupSnapshot{};
        if (memory_sampler_ != nullptr)
            peak_process_memory_mb_ = std::max(peak_process_memory_mb_,
                                              memory_sampler_->Sample().process_mb);

        const runtime::StartupSnapshot &snapshot = last_snapshot_;
        const std::string stage = snapshot.display_label.empty()
            ? StartupPhaseLabel(snapshot.phase) : snapshot.display_label;
        context.Text("AP1.0 baseline");
        context.Text("Stage: " + stage);
        context.Text("Build: " + std::string{BuildConfiguration()});
        if (!snapshot.asset)
        {
            context.Text("Asset observation: waiting", ui::UiTextRole::Muted);
            return;
        }

        const asset::AssetLoadSnapshot &asset_snapshot = *snapshot.asset;
        const asset::AssetLoadSummary &summary = asset_snapshot.summary;
        const std::uint32_t source_reads = summary.operations_started >= summary.cache_hits
            ? summary.operations_started - summary.cache_hits : 0;
        context.Section("Asset summary");
        context.Text("Asset wall: " + FormatMilliseconds(summary.wall_elapsed_us));
        context.Text("Operations: " + std::to_string(summary.operations_started) +
            " started, " + std::to_string(summary.operations_active) + " active, " +
            std::to_string(summary.operations_succeeded) + " succeeded, " +
            std::to_string(summary.operations_failed) + " failed");
        context.Text("Cache evidence: " + std::to_string(summary.cache_hits) +
            " Asset hits, " + std::to_string(source_reads) + " source reads");
        context.Text("Filesystem cache: not classified", ui::UiTextRole::Muted);
        char memory[64]{};
        std::snprintf(memory, sizeof(memory), "Process peak: %.1f MiB", peak_process_memory_mb_);
        context.Text(memory);

        constexpr std::array cost_columns{
            ui::UiTableColumn{"Phase"}, ui::UiTableColumn{"Exclusive cost"}};
        context.Table("startup.profiler.costs", cost_columns, 0.0F, true, [&]
        {
            const auto row = [&context](const std::string_view name, const std::uint64_t value)
            {
                context.TableRow();
                context.TableColumn(); context.Text(name);
                context.TableColumn(); context.Text(FormatMilliseconds(value));
            };
            row("Cache lookup", summary.cost.cumulative_cache_lookup_us);
            row("Loader queue", summary.cost.cumulative_loader_queue_wait_us);
            row("Source load", summary.cost.cumulative_source_load_us);
            row("Dependency wait", summary.cost.cumulative_dependency_wait_us);
            row("Registration", summary.cost.cumulative_registration_us);
        });
        context.Text("Source bytes: " + FormatBytes(summary.cost.measured_source_file_bytes) +
            " (" + std::to_string(summary.cost.source_file_measurement_count) + " measured)");
        context.Text("Decoded bytes: " + FormatBytes(summary.cost.measured_decoded_payload_bytes) +
            " (" + std::to_string(summary.cost.decoded_payload_measurement_count) + " measured)");

        if (context.Button({.id = "startup.profiler.asset_types.toggle",
                            .label = show_asset_types_ ? "By asset type  ▾" : "By asset type  ▸"}).activated)
            show_asset_types_ = !show_asset_types_;
        if (show_asset_types_)
        {
            constexpr std::array type_columns{
                ui::UiTableColumn{"Type"}, ui::UiTableColumn{"Ops"},
                ui::UiTableColumn{"Source"}, ui::UiTableColumn{"Decoded"},
                ui::UiTableColumn{"Source cost"}};
            context.Table("startup.profiler.types", type_columns, 0.0F, true, [&]
            {
                for (const asset::AssetLoadTypeSummary &type : asset_snapshot.type_summaries)
                {
                    context.TableRow("startup.profiler.type." + AssetTypeLabel(type.type));
                    context.TableColumn(); context.Text(AssetTypeLabel(type.type));
                    context.TableColumn(); context.Text(std::to_string(type.operations));
                    context.TableColumn(); context.Text(FormatBytes(type.source_file_bytes));
                    context.TableColumn(); context.Text(FormatBytes(type.decoded_payload_bytes));
                    context.TableColumn(); context.Text(FormatMilliseconds(type.source_load_us));
                }
            });
        }

        if (context.Button({.id = "startup.profiler.completed.toggle",
                            .label = show_completed_operations_ ? "Completed operations  ▾" :
                                                                   "Completed operations  ▸"}).activated)
            show_completed_operations_ = !show_completed_operations_;
        if (!show_completed_operations_)
            return;

        DrawSortButton(context, "startup.profiler.sort.completion", "Index",
                       StartupProfilerSortMode::Completion, sort_mode_);
        context.SameLine();
        DrawSortButton(context, "startup.profiler.sort.total", "Time",
                       StartupProfilerSortMode::TotalTime, sort_mode_);
        context.SameLine();
        DrawSortButton(context, "startup.profiler.sort.source", "Source",
                       StartupProfilerSortMode::SourceTime, sort_mode_);
        context.SameLine();
        DrawSortButton(context, "startup.profiler.sort.memory", "Memory",
                       StartupProfilerSortMode::Memory, sort_mode_);

        std::vector<const asset::AssetLoadObservation *> operations;
        operations.reserve(asset_snapshot.completed_operations.size());
        for (const asset::AssetLoadObservation &operation : asset_snapshot.completed_operations)
            operations.push_back(&operation);
        std::stable_sort(operations.begin(), operations.end(), [this](const auto *left, const auto *right)
        {
            return LessOperation(left, right, sort_mode_);
        });

        constexpr std::array operation_columns{
            ui::UiTableColumn{"#"}, ui::UiTableColumn{"Path"}, ui::UiTableColumn{"Total"},
            ui::UiTableColumn{"Source"}, ui::UiTableColumn{"Memory"}, ui::UiTableColumn{"State"}};
        context.Table("startup.profiler.completed", operation_columns, 240.0F, true, [&]
        {
            context.VirtualList("startup.profiler.completed.rows", operations.size(), 20.0F,
                false, [&context, &operations](const ui::UiListRange range)
                {
                    for (std::size_t row = range.first; row < range.last; ++row)
                    {
                        const asset::AssetLoadObservation &operation = *operations[row];
                        const std::string id = "startup.profiler.operation." +
                            std::to_string(operation.completion_index);
                        context.TableRow(id, false, operation.display_path);
                        context.TableColumn(); context.Text(std::to_string(operation.completion_index));
                        context.TableColumn(); context.Text(operation.display_path);
                        context.TableColumn(); context.Text(FormatMilliseconds(operation.timing.inclusive_elapsed_us));
                        context.TableColumn(); context.Text(FormatMilliseconds(operation.timing.source_load_us));
                        context.TableColumn(); context.Text(FormatBytes(OperationBytes(operation)));
                        context.TableColumn(); context.Text(operation.state == asset::AssetLoadState::Succeeded
                            ? "Succeeded" : "Failed");
                        if (!operation.diagnostic.empty())
                            context.Text(operation.diagnostic, ui::UiTextRole::Muted);
                    }
                });
        });
    }
}
