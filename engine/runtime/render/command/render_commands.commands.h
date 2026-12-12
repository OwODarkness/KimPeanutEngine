#pragma once

#include "command/command_declaration.h"
#include "engine/runtime/render/command/render_commands.commands.generated.h"

KP_COMMAND(PathTraceProbe,
    Name("render.path_tracing.probe"), Provider("RenderDiagnostics"),
    Description("Select the RT path-tracing diagnostic output"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(mode, Enum, Required, Values("beauty", "primary_visibility", "primary_normal", "primary_albedo", "direct_only", "surface_parameters", "ray_query_visibility", "ray_cone_filtering", "low_spp_preview", "beauty_denoise", "single_light_preview"))))

KP_COMMAND(PathTraceSettings,
    Name("render.path_tracing.configure"), Provider("RenderSettings"),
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
    Name("render.screen_space_ao.configure"), Provider("RenderSettings"),
    Description("Set screen-space ambient-occlusion enable, radius, bias, strength, and quality"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(enabled, Boolean, Required), Arg(radius, Float, Required),
        Arg(bias, Float, Required), Arg(strength, Float, Required),
        Arg(quality, Enum, Required, Values("low", "medium", "high"))))

KP_COMMAND(TemporalAaSettings,
    Name("render.temporal_aa.configure"), Provider("RenderSettings"),
    Description("Set raster temporal anti-aliasing enable and history weight"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(enabled, Boolean, Required), Arg(history_weight, Float, Required)))

KP_COMMAND(PathTraceFailNext,
    Name("render.path_tracing.debug.fail_next_dispatch"), Provider("RenderDiagnostics"),
    Description("Reject one path-trace pass before backend dispatch for recovery validation"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem), Arguments())

KP_COMMAND(HeightFogSettings,
    Name("render.height_fog.configure"), Provider("RenderSettings"),
    Description("Set raster exponential height fog"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(
        Arg(enabled, Boolean, Required), Arg(affect_sky, Boolean, Required),
        Arg(density, Float, Required), Arg(reference_height, Float, Required),
        Arg(height_falloff, Float, Required), Arg(max_distance, Float, Required),
        Arg(red, Float, Required), Arg(green, Float, Required), Arg(blue, Float, Required)))

KP_COMMAND(CaptureScreenshot,
    Name("render.screenshot"), Provider("RenderCapture"),
    Description("Capture a rendered final, host output, or diagnostic view and export it as a PNG"),
    Category(Render), Thread(Game), Flags(AgentAllowed, LuaAllowed),
    Registration(ProviderAttached), Requires(RenderCapture),
    Arguments(
        Arg(path, String, Optional),
        Arg(view, Enum, Optional, Default("scene_color"), Values("scene_color", "linear_depth", "world_normal", "base_color", "material_params", "shadow_visibility", "spot_shadow_depth", "spot_shadow_visibility", "point_shadow_depth", "point_shadow_visibility", "selection_mask", "screen_space_ao_raw", "screen_space_ao_filtered", "motion_vectors", "temporal_difference", "fog_transmittance", "diffuse_source", "diffuse_irradiance", "gi_confidence", "hiz_min", "hiz_max", "hiz_validity", "ssgi_raw", "ssgi_filtered", "ssgi_coverage", "ssgi_steps", "ssgi_hit_class", "ssgi_unknown", "ssgi_temporal", "ssgi_history_length", "ssgi_history_weight", "ssgi_temporal_confidence", "probe_anchors", "probe_radiance", "probe_ray_work", "probe_acceptance", "world_irradiance", "world_distance", "world_coverage", "world_probes", "world_rays", "area_shadow_raw", "area_shadow_visibility", "area_shadow_history_length", "host_output", "live2d")),
        Arg(max_dimension, UnsignedInteger, Optional),
        Arg(delay_frames, UnsignedInteger, Optional)))

KP_COMMAND(GeometryView,
    Name("render.geometry.view"), Provider("RenderDiagnostics"),
    Description("Query or request geometry diagnostic shading; effective reports the latest rendered frame"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(mode, Enum, Optional, Values("lit", "triangles", "clusters"))))

KP_COMMAND(ComputeIndirectFixture,
    Name("render.geometry.compute_fixture"), Provider("RenderDiagnostics"),
    Description("Run or query the bounded CG2 compute/indirect graph and pixel readback"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(mode, Enum, Optional, Values("normal", "empty", "fail_binding", "fail_producer", "skip_producer", "invalid_range"))))

KP_COMMAND(ClusterReference,
    Name("render.geometry.cluster"), Provider("RenderDiagnostics"),
    Description("Query or select CG3 resident full-detail/CPU oracle diagnostics"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(mode, Enum, Optional, Values("source", "full", "flat", "bvh", "gpu")),
        Arg(threshold, Float, Optional), Arg(resident_mib, UnsignedInteger, Optional),
        Arg(scratch_mib, UnsignedInteger, Optional), Arg(reload, Boolean, Optional, Default(false)),
        Arg(fail_upload, Boolean, Optional, Default(false)),
        Arg(culling, Boolean, Optional), Arg(full_detail, Boolean, Optional),
        Arg(compare, Boolean, Optional, Default(false)), Arg(queue_limit, UnsignedInteger, Optional),
        Arg(command_limit, UnsignedInteger, Optional), Arg(fail_reset, Boolean, Optional)))

KP_COMMAND(LabDescribe,
    Name("render.lab.describe"), Provider("RenderDiagnostics"),
    Description("List shader unit cases and the currently selectable SSAO filter"),
    Category(Render), Thread(Game), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments())

KP_COMMAND(LabFreeze,
    Name("render.lab.freeze"), Provider("RenderDiagnostics"),
    Description("Capture one frame and verify exact production replay before publishing a fixture"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(selection, String, Required)))

KP_COMMAND(LabRun,
    Name("render.lab.run"), Provider("RenderDiagnostics"),
    Description("Execute one isolated shader case or compare a candidate against a frozen fixture"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(
        Arg(case_id, Enum, Optional, Values("lighting.directional.normal_incidence", "gi.compose.confidence",
                                           "particles.candle")),
        Arg(fixture, UnsignedInteger, Optional),
        Arg(candidate, Enum, Optional, Values("production", "ao.radius1")),
        Arg(policy, Enum, Optional, Values("quick", "benchmark"))))

KP_COMMAND(LabReport,
    Name("render.lab.report"), Provider("RenderDiagnostics"),
    Description("Read the latest report or poll a shader experiment by ID"),
    Category(Render), Thread(Game), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(experiment, UnsignedInteger, Optional)))

KP_COMMAND(LabRelease,
    Name("render.lab.release"), Provider("RenderDiagnostics"),
    Description("Cancel a running experiment or release a frozen fixture"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(experiment, UnsignedInteger, Optional), Arg(fixture, UnsignedInteger, Optional)))

KP_COMMAND(LabMeasureGi,
    Name("render.lab.measure_gi"), Provider("RenderDiagnostics"),
    Description("Measure linear GI source and irradiance over a top-left pixel region on one frame"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(Arg(selection, String, Required), Arg(x, UnsignedInteger, Required),
        Arg(y, UnsignedInteger, Required), Arg(width, UnsignedInteger, Required),
        Arg(height, UnsignedInteger, Required)))
