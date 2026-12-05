#pragma once

#include <array>
#include "render/render_camera.h"
#include "render/render_target.h"
#include "render/temporal_jitter.h"
#include "hierarchical_depth.h"

namespace kpengine::render
{
    struct alignas(16) ScreenTraceConstants
    {
        Matrix4f projection, inverse_projection, view;
        Vector4f extent, trace_settings, depth_levels, policy, filter_settings;
    };
    static_assert(sizeof(ScreenTraceConstants) == 272);

    inline ScreenTraceConstants MakeScreenTraceConstants(const RenderCamera &camera, Vector2f jitter, uint32_t width, uint32_t height)
    {
        const auto data = camera.GetCameraData();
        const auto projection = ApplyTemporalJitter(data.proj.Transpose(), jitter);
        return {projection.Transpose(), projection.Inverse().Transpose(), data.view,
            {float(width), float(height), float((width + 1) / 2), float((height + 1) / 2)}, {}, {},
            {camera.GetNearPlane(), camera.GetFarPlane(), camera.GetProjectionMode() == CameraProjectionMode::Orthographic ? 1.f : 0.f, 0.f}, {}};
    }

    inline bool SetScreenTraceDepthLevels(ScreenTraceConstants &data, const RenderTarget &base,
        const std::array<const RenderTarget *, 4> &depths)
    {
        for (uint32_t index = 0; index < 4; ++index)
        {
            const auto *depth = depths[index];
            if (!depth || !depth->IsValid()) return false;
            uint32_t level = 0;
            while (level < HierarchicalDepth::MaxLevels &&
                (HierarchicalDepth::Dimension(base.GetWidth(), level) != depth->GetWidth() ||
                 HierarchicalDepth::Dimension(base.GetHeight(), level) != depth->GetHeight())) ++level;
            if (level == HierarchicalDepth::MaxLevels) return false;
            data.depth_levels[index] = float(level);
            if (index && level) data.filter_settings.y_ = float(index);
        }
        return true;
    }
}
