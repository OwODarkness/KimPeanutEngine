#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "graphics/backend/common/api.h"
#include "math/math_header.h"

namespace kpengine::data { struct PipelineArtifact; struct ShaderData; }
namespace kpengine::graphics
{
    class CommandRecorder;
    class RenderBackend;
}

namespace kpengine::render
{
    class FrameContext;
    class FullscreenPassResources;
    class PreparedRenderAssetCatalog;
    class RenderCamera;
    class RenderTarget;
    struct ParticlePacket;

    class ParticlePass final
    {
    public:
        using Packets = std::span<const std::shared_ptr<const ParticlePacket>>;
        struct Result
        {
            bool succeeded = false;
            uint32_t instances = 0;
            uint32_t draw_calls = 0;
            uint64_t upload_bytes = 0;
        };

        ParticlePass() = default;
        ParticlePass(const ParticlePass &) = delete;
        ParticlePass &operator=(const ParticlePass &) = delete;

        bool PrepareResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets,
                              const data::PipelineArtifact &pipeline);
        bool PrepareResources(graphics::RenderBackend &backend, data::ShaderData &vertex, data::ShaderData &fragment);
        void Cleanup(graphics::RenderBackend &backend);
        Result Record(FrameContext &frame, const RenderCamera &camera, Vector2f jitter, Packets packets,
                      const RenderTarget &gbuffer, const FullscreenPassResources &fullscreen,
                      graphics::CommandRecorder &recorder);
        Result Record(FrameContext &frame, const RenderCamera &camera, Vector2f jitter, Packets packets,
                      graphics::TextureHandle depth, const FullscreenPassResources &fullscreen,
                      graphics::CommandRecorder &recorder);

    private:
        struct alignas(16) Instance
        {
            Vector4f center_size;
            Vector4f color_opacity;
        };
        bool PackVisible(const RenderCamera &camera, Packets packets);

        graphics::PipelineHandle pipeline_{};
        graphics::MeshHandle quad_{};
        std::vector<Instance> instances_;
    };
}
