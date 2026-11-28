#ifndef KPENGINE_RUNTIME_RUNTIME_GLOBAL_COMMANDS_COMMANDS_H
#define KPENGINE_RUNTIME_RUNTIME_GLOBAL_COMMANDS_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/runtime/runtime_global_commands.commands.generated.h"

KP_COMMAND(LevelReload,
    Name("level.reload"), Provider("RuntimeLevel"),
    Description("Unload and recreate the active startup level"),
    Category(Gameplay), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(StartupLevel), Arguments())

KP_COMMAND(PathTraceProbe,
    Name("render.path_trace_probe"), Provider("RenderDiagnostics"),
    Description("Select the RT path-tracing diagnostic output"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(mode, Enum, Required, Values("beauty", "primary_visibility", "primary_normal", "primary_albedo", "direct_only", "surface_parameters", "ray_query_visibility", "ray_cone_filtering", "low_spp_preview", "beauty_denoise", "single_light_preview"))))

KP_COMMAND(PathTraceSettings,
    Name("render.path_trace_settings"), Provider("RenderSettings"),
    Description("Set independent path-tracing work, visibility, reconstruction and lighting settings"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(
        Arg(enabled, Boolean, Required), Arg(hybrid_ray_query_shadows, Boolean, Required),
        Arg(visibility_method, Enum, Required, Values("ray_pipeline", "ray_query")),
        Arg(samples_per_dispatch, UnsignedInteger, Required),
        Arg(maximum_continuation_bounces, UnsignedInteger, Required),
        Arg(reconstruction, Enum, Required, Values("raw", "guided_preview", "variance_denoise")),
        Arg(adaptive_moving_reconstruction, Enum, Required, Values("raw", "guided_preview", "variance_denoise")),
        Arg(direct_light_sampling, Enum, Required, Values("all_lights", "uniform_one_light")),
        Arg(sampling_policy, Enum, Required, Values("fixed", "adaptive_camera_motion")),
        Arg(moving_samples_per_dispatch, UnsignedInteger, Required),
        Arg(settled_samples_per_dispatch, UnsignedInteger, Required),
        Arg(quality_2spp_samples_per_dispatch, UnsignedInteger, Required),
        Arg(quality_2spp_sample_threshold, UnsignedInteger, Required),
        Arg(quality_1spp_sample_threshold, UnsignedInteger, Required),
        Arg(quality_maintenance_samples_per_dispatch, UnsignedInteger, Required),
        Arg(settle_frame_threshold, UnsignedInteger, Required),
        Arg(camera_translation_threshold, Float, Required),
        Arg(camera_rotation_threshold_degrees, Float, Required),
        Arg(output_probe, Enum, Required, Values("beauty", "primary_visibility", "primary_normal", "primary_albedo", "direct_only", "surface_parameters", "ray_cone_filtering"))))

KP_COMMAND(ScreenSpaceAoSettings,
    Name("render.screen_space_ao_settings"), Provider("RenderSettings"),
    Description("Set screen-space ambient-occlusion enable, radius, bias, strength, and quality"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(enabled, Boolean, Required), Arg(radius, Float, Required),
        Arg(bias, Float, Required), Arg(strength, Float, Required),
        Arg(quality, Enum, Required, Values("low", "medium", "high"))))

KP_COMMAND(TemporalAaSettings,
    Name("render.temporal_aa_settings"), Provider("RenderSettings"),
    Description("Set raster temporal anti-aliasing enable and history weight"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(enabled, Boolean, Required), Arg(history_weight, Float, Required)))

KP_COMMAND(PathTraceFailNext,
    Name("render.path_trace_fail_next"), Provider("RenderDiagnostics"),
    Description("Reject one path-trace pass before backend dispatch for recovery validation"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem), Arguments())

#endif
