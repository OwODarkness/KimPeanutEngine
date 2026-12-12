#include "render_command_provider.h"

#include <utility>
#include "render_commands.commands.h"

namespace kpengine::render
{
    namespace command = runtime::command;
    namespace
    {
        CaptureView ToCaptureView(const std::string &view)
        {
            if (view == "linear_depth") return CaptureView::LinearDepth;
            if (view == "world_normal") return CaptureView::WorldNormal;
            if (view == "base_color") return CaptureView::BaseColor;
            if (view == "material_params") return CaptureView::MaterialParams;
            if (view == "shadow_visibility") return CaptureView::ShadowVisibility;
            if (view == "spot_shadow_depth") return CaptureView::SpotShadowDepth;
            if (view == "spot_shadow_visibility") return CaptureView::SpotShadowVisibility;
            if (view == "point_shadow_depth") return CaptureView::PointShadowDepth;
            if (view == "point_shadow_visibility") return CaptureView::PointShadowVisibility;
            if (view == "selection_mask") return CaptureView::SelectionMask;
            if (view == "screen_space_ao_raw") return CaptureView::ScreenSpaceAoRaw;
            if (view == "screen_space_ao_filtered") return CaptureView::ScreenSpaceAoFiltered;
            if (view == "fog_transmittance") return CaptureView::FogTransmittance;
            if (view == "diffuse_source") return CaptureView::DiffuseSourceRadiance;
            if (view == "diffuse_irradiance") return CaptureView::DiffuseIrradiance;
            if (view == "ssgi_raw") return CaptureView::SsgiRaw;
            if (view == "ssgi_filtered") return CaptureView::SsgiFiltered;
            if (view == "ssgi_coverage") return CaptureView::SsgiCoverage;
            if (view == "ssgi_steps") return CaptureView::SsgiSteps;
            if (view == "ssgi_hit_class") return CaptureView::SsgiHitClass;
            if (view == "ssgi_unknown") return CaptureView::SsgiUnknown;
            if (view == "ssgi_temporal") return CaptureView::SsgiTemporal;
            if (view == "ssgi_history_length") return CaptureView::SsgiHistoryLength;
            if (view == "ssgi_history_weight") return CaptureView::SsgiHistoryWeight;
            if (view == "ssgi_temporal_confidence") return CaptureView::SsgiTemporalConfidence;
            if (view == "probe_anchors") return CaptureView::ProbeAnchors;
            if (view == "probe_radiance") return CaptureView::ProbeRadiance;
            if (view == "probe_ray_work") return CaptureView::ProbeRayWork;
            if (view == "world_irradiance") return CaptureView::WorldIrradiance;
            if (view == "world_distance") return CaptureView::WorldDistance;
            if (view == "world_coverage") return CaptureView::WorldCoverage;
            if (view == "world_probes") return CaptureView::WorldProbes;
            if (view == "world_rays") return CaptureView::WorldRays;
            if (view == "area_shadow_raw") return CaptureView::AreaShadowRaw;
            if (view == "area_shadow_visibility") return CaptureView::AreaShadowVisibility;
            if (view == "area_shadow_history_length") return CaptureView::AreaShadowHistoryLength;
            if (view == "probe_acceptance") return CaptureView::ProbeAcceptance;
            if (view == "hiz_min") return CaptureView::HiZMinimum;
            if (view == "hiz_max") return CaptureView::HiZMaximum;
            if (view == "hiz_validity") return CaptureView::HiZValidity;
            if (view == "gi_confidence") return CaptureView::GiConfidence;
            if (view == "motion_vectors") return CaptureView::MotionVectors;
            if (view == "temporal_difference") return CaptureView::TemporalDifference;
            // Preserve the existing host-output spelling used by Live2D workflows.
            if (view == "host_output") return CaptureView::HostOutput;
            if (view == "live2d") return CaptureView::HostOutput;
            return CaptureView::SceneColor;
        }

    }

    command::CommandRegistrationResult RegisterRenderScreenshotCommand(
        command::CommandRegistry &registry, RenderScreenshotSubmit submit)
    {
        if (!submit)
            return {{}, command::CommandRegistrationStatus::InvalidDescriptor,
                    "Render capture requires an export route"};
        return registry.Register(
            command::generated::engine_runtime_render_command_render_commands_commands::Bind_CaptureScreenshot(
                [submit = std::move(submit)](const command::CommandCall &call,
                                             const command::CommandContext &context)
                {
                    return submit(ToCaptureView(std::get<std::string>(call.arguments.at("view"))),
                                  call, context);
                }));
    }
}
