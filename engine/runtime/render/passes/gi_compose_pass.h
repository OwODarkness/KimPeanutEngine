#pragma once

#include "graphics/backend/common/render_backend.h"
#include "render/gi/gi_inputs.h"
#include "render/render_target.h"

namespace kpengine::render
{
    class FrameContext;
    class PreparedRenderAssetCatalog;
    class FullscreenPassResources;

    struct alignas(16) GiComposeConstants
    {
        Vector4f irradiance{};
        Vector4f mode{};
    };
    static_assert(sizeof(GiComposeConstants) == 32);

    class GiComposePass final
    {
    public:
        static graphics::PipelineDesc DescribePipeline(data::ShaderData &vertex, data::ShaderData &fragment);
        bool PrepareResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets);
        void Cleanup(graphics::RenderBackend &backend);
        bool Record(FrameContext &frame, const RenderTarget &lighting, const RenderTarget &irradiance,
                    const RenderTarget &gbuffer, const FullscreenPassResources &fullscreen,
                    graphics::CommandRecorder &recorder, Vector4f constant_irradiance,
                    bool write_constant, bool enabled = true);
    private:
        graphics::PipelineHandle pipeline_{};
    };
}
