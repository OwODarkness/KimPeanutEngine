#include "render_command_provider.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "render_commands.commands.h"
#include "render/render_system.h"
#include "render/settings/render_settings.h"

namespace kpengine::render
{
    namespace command = runtime::command;
    namespace command_specs = command::generated::engine_runtime_render_command_render_commands_commands;

    RenderCommandRegistrationResult RegisterRenderCommands(
        command::CommandRegistry &registry,
        std::function<RenderSystem *()> resolve_render_system,
        RenderSettingsCommandSubmit submit_settings_edit)
    {
        RenderCommandRegistrationResult result;
        if (!resolve_render_system || !submit_settings_edit)
        {
            result.diagnostic = "Render command provider requires render and settings routes";
            return result;
        }
        size_t index = 0;
        const auto add = [&](command::CommandDesc descriptor)
        {
            if (index >= result.registrations.size())
            {
                result.diagnostic = "Render command registration capacity exceeded";
                result.registrations = {};
                return false;
            }
            auto registration = registry.Register(std::move(descriptor));
            if (!registration.IsSuccess())
            {
                result.diagnostic = registration.diagnostic;
                result.registrations = {};
                return false;
            }
            result.registrations[index++] = std::move(registration.registration);
            return true;
        };

        if (!add(command_specs::Bind_PathTraceProbe(
            [resolve_render_system](const command::CommandCall &call,
                   const command::CommandContext &context)
            {
                RenderSystem *render_system = resolve_render_system();
                const std::string &mode =
                    std::get<std::string>(call.arguments.at("mode"));
                PathTraceProbeMode probe_mode =
                    PathTraceProbeMode::Beauty;
                if (mode == "primary_visibility")
                    probe_mode = PathTraceProbeMode::PrimaryVisibility;
                else if (mode == "primary_normal")
                    probe_mode = PathTraceProbeMode::PrimaryNormal;
                else if (mode == "primary_albedo")
                    probe_mode = PathTraceProbeMode::PrimaryAlbedo;
                else if (mode == "direct_only")
                    probe_mode = PathTraceProbeMode::DirectOnly;
                else if (mode == "surface_parameters")
                    probe_mode = PathTraceProbeMode::SurfaceParameters;
                else if (mode == "ray_query_visibility")
                    probe_mode = PathTraceProbeMode::RayQueryVisibility;
                else if (mode == "ray_cone_filtering")
                    probe_mode = PathTraceProbeMode::RayConeFiltering;
                else if (mode == "low_spp_preview")
                    probe_mode = PathTraceProbeMode::LowSppPreview;
                else if (mode == "beauty_denoise")
                    probe_mode = PathTraceProbeMode::BeautyDenoise;
                else if (mode == "single_light_preview")
                    probe_mode = PathTraceProbeMode::SingleLightPreview;
                if (!render_system)
                {
                    return command::CommandResult{
                        command::CommandStatus::Failed,
                        "RenderSystem is unavailable",
                        context.request_id,
                        {}};
                }
                if (!context.complete ||
                    !render_system->RequestPathTraceProbeMode(
                        probe_mode,
                        [complete = context.complete,
                         request_id = context.request_id,
                         mode](PathTraceSettingsApplyResult result)
                        {
                            const bool applied = result.outcome ==
                                PathTraceSettingsApplyOutcome::Applied;
                            complete({applied ? command::CommandStatus::Success
                                              : command::CommandStatus::Cancelled,
                                      applied ? "Path-trace probe applied"
                                              : "Path-trace probe was superseded or cancelled",
                                      request_id,
                                      {{"mode", mode}}});
                        }))
                {
                    return command::CommandResult{
                        command::CommandStatus::Failed,
                        "Render rejected the path-trace probe request",
                        context.request_id,
                        {}};
                }
                return command::CommandResult{
                    command::CommandStatus::Pending,
                    "Path-trace probe is pending safe-frame application",
                    context.request_id,
                    {}};
            })))
            return result;

        if (!add(command_specs::Bind_PathTraceSettings(
            [resolve_render_system, submit_settings_edit](const command::CommandCall &call,
                   const command::CommandContext &context)
            {
                RenderSystem *render_system = resolve_render_system();
                if (!render_system)
                {
                    return command::CommandResult{
                        command::CommandStatus::Failed,
                        "RenderSystem is unavailable",
                        context.request_id,
                        {}};
                }

                const auto visibility = ParsePathTraceVisibilityMethod(
                    std::get<std::string>(call.arguments.at("visibility_method")));
                const auto reconstruction = ParsePathTraceReconstruction(
                    std::get<std::string>(call.arguments.at("reconstruction")));
                const auto adaptive_moving_reconstruction =
                    ParsePathTraceReconstruction(std::get<std::string>(
                        call.arguments.at("adaptive_moving_reconstruction")));
                const auto light_sampling =
                    ParsePathTraceDirectLightSampling(
                        std::get<std::string>(
                            call.arguments.at("direct_light_sampling")));
                const auto sampling_policy = ParsePathTraceSamplingPolicy(
                    std::get<std::string>(call.arguments.at("sampling_policy")));
                const auto output_probe = ParsePathTraceOutputProbe(
                    std::get<std::string>(call.arguments.at("output_probe")));
                const uint64_t samples = std::get<uint64_t>(
                    call.arguments.at("samples_per_dispatch"));
                const uint64_t bounces = std::get<uint64_t>(
                    call.arguments.at("maximum_continuation_bounces"));
                const uint64_t moving_samples = std::get<uint64_t>(
                    call.arguments.at("moving_samples_per_dispatch"));
                const uint64_t settled_samples = std::get<uint64_t>(
                    call.arguments.at("settled_samples_per_dispatch"));
                const uint64_t maintenance_samples = std::get<uint64_t>(
                    call.arguments.at("quality_maintenance_samples_per_dispatch"));
                const uint64_t quality_2spp_samples = std::get<uint64_t>(
                    call.arguments.at("quality_2spp_samples_per_dispatch"));
                const uint64_t quality_2spp_threshold = std::get<uint64_t>(
                    call.arguments.at("quality_2spp_sample_threshold"));
                const uint64_t quality_1spp_threshold = std::get<uint64_t>(
                    call.arguments.at("quality_1spp_sample_threshold"));
                const uint64_t settle_frames = std::get<uint64_t>(
                    call.arguments.at("settle_frame_threshold"));
                if (!visibility || !reconstruction ||
                    !adaptive_moving_reconstruction || !light_sampling ||
                    !sampling_policy || !output_probe ||
                    samples > std::numeric_limits<uint32_t>::max() ||
                    bounces > std::numeric_limits<uint32_t>::max() ||
                    moving_samples > std::numeric_limits<uint32_t>::max() ||
                    settled_samples > std::numeric_limits<uint32_t>::max() ||
                    maintenance_samples > std::numeric_limits<uint32_t>::max() ||
                    quality_2spp_samples > std::numeric_limits<uint32_t>::max() ||
                    quality_2spp_threshold > std::numeric_limits<uint32_t>::max() ||
                    quality_1spp_threshold > std::numeric_limits<uint32_t>::max() ||
                    settle_frames > std::numeric_limits<uint32_t>::max())
                {
                    return command::CommandResult{
                        command::CommandStatus::InvalidArguments,
                        "Path-tracing settings are invalid",
                        context.request_id,
                        {}};
                }

                PathTraceSettings settings{};
                settings.path_tracing_enabled = std::get<bool>(
                    call.arguments.at("enabled"));
                settings.hybrid_ray_query_shadows_enabled = std::get<bool>(
                    call.arguments.at("hybrid_ray_query_shadows"));
                settings.visibility_method = *visibility;
                settings.samples_per_dispatch = static_cast<uint32_t>(samples);
                settings.maximum_continuation_bounces =
                    static_cast<uint32_t>(bounces);
                settings.reconstruction = *reconstruction;
                settings.adaptive_moving_reconstruction =
                    *adaptive_moving_reconstruction;
                settings.direct_light_sampling = *light_sampling;
                settings.sampling_policy = *sampling_policy;
                settings.moving_samples_per_dispatch =
                    static_cast<uint32_t>(moving_samples);
                settings.settled_samples_per_dispatch =
                    static_cast<uint32_t>(settled_samples);
                settings.quality_maintenance_samples_per_dispatch =
                    static_cast<uint32_t>(maintenance_samples);
                settings.quality_2spp_samples_per_dispatch =
                    static_cast<uint32_t>(quality_2spp_samples);
                settings.quality_2spp_sample_threshold =
                    static_cast<uint32_t>(quality_2spp_threshold);
                settings.quality_1spp_sample_threshold =
                    static_cast<uint32_t>(quality_1spp_threshold);
                settings.settle_frame_threshold =
                    static_cast<uint32_t>(settle_frames);
                settings.camera_translation_threshold = static_cast<float>(
                    std::get<double>(
                        call.arguments.at("camera_translation_threshold")));
                settings.camera_rotation_threshold_degrees = static_cast<float>(
                    std::get<double>(call.arguments.at(
                        "camera_rotation_threshold_degrees")));
                return submit_settings_edit(
                    "render.path_tracing",
                    MakePathTraceSettingValues(settings), context,
                    *output_probe);
            })))
            return result;

        if (!add(command_specs::Bind_ScreenSpaceAoSettings(
            [resolve_render_system, submit_settings_edit](const command::CommandCall &call,
                   const command::CommandContext &context)
            {
                RenderSystem *render_system = resolve_render_system();
                if (!render_system)
                {
                    return command::CommandResult{
                        command::CommandStatus::Failed,
                        "RenderSystem is unavailable",
                        context.request_id,
                        {}};
                }
                const std::string &quality =
                    std::get<std::string>(call.arguments.at("quality"));
                ScreenSpaceAoQuality parsed_quality{};
                if (quality == "low")
                    parsed_quality = ScreenSpaceAoQuality::Low;
                else if (quality == "medium")
                    parsed_quality = ScreenSpaceAoQuality::Medium;
                else if (quality == "high")
                    parsed_quality = ScreenSpaceAoQuality::High;
                else
                {
                    return command::CommandResult{
                        command::CommandStatus::InvalidArguments,
                        "SSAO quality must be low, medium, or high",
                        context.request_id,
                        {}};
                }
                const ScreenSpaceAoSettings settings{
                    std::get<bool>(call.arguments.at("enabled")),
                    static_cast<float>(std::get<double>(
                        call.arguments.at("radius"))),
                    static_cast<float>(std::get<double>(
                        call.arguments.at("bias"))),
                    static_cast<float>(std::get<double>(
                        call.arguments.at("strength"))),
                    parsed_quality};
                ScreenSpaceAoSettings normalized = settings;
                normalized.radius = std::clamp(normalized.radius, 0.05f, 2.0f);
                normalized.bias = std::clamp(
                    normalized.bias, 0.0f, normalized.radius * 0.5f);
                normalized.strength = std::clamp(normalized.strength, 0.0f, 4.0f);
                return submit_settings_edit(
                    "render.screen_space_ao",
                    MakeScreenSpaceAoSettingValues(normalized), context, std::nullopt);
            })))
            return result;

        if (!add(command_specs::Bind_TemporalAaSettings(
            [resolve_render_system, submit_settings_edit](const command::CommandCall &call,
                   const command::CommandContext &context)
            {
                RenderSystem *render_system = resolve_render_system();
                if (!render_system)
                {
                    return command::CommandResult{
                        command::CommandStatus::Failed,
                        "RenderSystem is unavailable",
                        context.request_id,
                        {}};
                }
                const TemporalAaSettings settings{
                    std::get<bool>(call.arguments.at("enabled")),
                    static_cast<float>(std::get<double>(
                        call.arguments.at("history_weight")))};
                return submit_settings_edit(
                    "render.temporal_aa",
                    MakeTemporalAaSettingValues(settings), context, std::nullopt);
            })))
            return result;

        if (!add(command_specs::Bind_PathTraceFailNext(
            [resolve_render_system](const command::CommandCall &,
                   const command::CommandContext &context)
            {
                RenderSystem *render_system = resolve_render_system();
                if (!render_system)
                {
                    return command::CommandResult{
                        command::CommandStatus::Failed,
                        "RenderSystem is unavailable",
                        context.request_id,
                        {}};
                }
                render_system->RequestPathTraceDispatchFailureInjection();
                return command::CommandResult{
                    command::CommandStatus::Success,
                    "One path-trace pass rejection scheduled",
                    context.request_id,
                    {}};
            })))
            return result;

        if (!add(command_specs::Bind_HeightFogSettings(
            [submit = std::move(submit_settings_edit)](const command::CommandCall &call,
                                                                    const command::CommandContext &context) {
                             if (!submit)
                                 return command::CommandResult{command::CommandStatus::Failed,
                                     "Render settings edit route is unavailable", context.request_id, {}};
                             const auto number = [&call](const char *name) {
                                 return static_cast<float>(std::get<double>(call.arguments.at(name)));
                             };
                             const HeightFogSettings settings{
                                 std::get<bool>(call.arguments.at("enabled")),
                                 std::get<bool>(call.arguments.at("affect_sky")),
                                 number("density"), number("reference_height"), number("height_falloff"),
                                 number("max_distance"), {number("red"), number("green"), number("blue")}};
                             return submit("render.height_fog",
                                           MakeHeightFogSettingValues(settings), context, std::nullopt);
                         })))
            return result;

        if (!add(command_specs::Bind_GeometryView(
            [resolve_render_system](const command::CommandCall &call,
                                    const command::CommandContext &context)
            {
                RenderSystem *const render_system = resolve_render_system();
                if (!render_system)
                    return command::CommandResult{command::CommandStatus::Failed,
                        "RenderSystem is unavailable", context.request_id, {}};
                const auto mode = call.arguments.find("mode");
                if (mode != call.arguments.end())
                {
                    const bool triangles = std::get<std::string>(mode->second) == "triangles";
                    if (triangles && !render_system->GetGeometryDiagnosticInfo().triangles_available)
                        return command::CommandResult{command::CommandStatus::Failed,
                            "Triangle view is unavailable on the current renderer", context.request_id, {}};
                    render_system->SetGeometryDiagnosticView(triangles
                        ? GeometryDiagnosticView::Triangles : GeometryDiagnosticView::Lit);
                }
                const auto info = render_system->GetGeometryDiagnosticInfo();
                return command::CommandResult{command::CommandStatus::Success,
                    mode == call.arguments.end() ? "Geometry view queried" : "Geometry view requested for the next frame",
                    context.request_id,
                    {{"requested", std::string(info.requested == GeometryDiagnosticView::Triangles ? "triangles" : "lit")},
                     {"effective", std::string(info.effective == GeometryDiagnosticView::Triangles ? "triangles" : "lit")},
                     {"triangles_available", info.triangles_available}}};
            })))
            return result;

        if (!add(command_specs::Bind_ComputeIndirectFixture(
            [resolve_render_system](const command::CommandCall &call, const command::CommandContext &context)
            {
                const auto system = resolve_render_system();
                if (!system) return command::CommandResult{command::CommandStatus::Failed,
                    "RenderSystem is unavailable", context.request_id, {}};
                if (const auto mode = call.arguments.find("mode"); mode != call.arguments.end())
                    if (!system->RequestComputeIndirectFixture(std::get<std::string>(mode->second)))
                        return command::CommandResult{command::CommandStatus::Failed,
                            "Fixture is busy", context.request_id, {}};
                const auto status = system->GetComputeIndirectFixtureStatus();
                return command::CommandResult{command::CommandStatus::Success, status.diagnostic, context.request_id,
                    {{"state", status.state}, {"mode", status.mode}, {"attempt", status.attempt},
                     {"supported", status.supported}, {"green_pixels", uint64_t(status.green_pixels)},
                     {"other_pixels", uint64_t(status.other_pixels)}, {"live_resources", uint64_t(status.live_resources)}}};
            }))) return result;

        result.succeeded = true;
        return result;
    }
}
