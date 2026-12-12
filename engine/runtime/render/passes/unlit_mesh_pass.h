#pragma once

#include "fullscreen_pass_resources.h"
#include "data/shader.h"

namespace kpengine::render
{
    // Small prepared scene for a single unlit mesh and a fullscreen resolve.
    struct UnlitMeshProduct
    {
        data::MeshData mesh;
        data::TextureData texture;
        data::ShaderData vertex, fragment, fullscreen_vertex, fullscreen_fragment;
    };

    class UnlitMeshPass final
    {
    public:
        bool Initialize(graphics::RenderBackend &, UnlitMeshProduct &);
        bool Record(graphics::RenderBackend &, const std::array<float, 16> &transform);
        void Cleanup(graphics::RenderBackend &);

    private:
        bool Resize(graphics::RenderBackend &, graphics::Extent2D);
        FullscreenPassResources fullscreen_;
        graphics::PipelineHandle scene_, resolve_;
        graphics::MeshHandle mesh_;
        graphics::BufferHandle transform_;
        graphics::TextureHandle texture_;
        graphics::SamplerHandle sampler_;
        graphics::DescriptorSetHandle matrix_set_, material_set_, resolve_set_;
        graphics::RenderTargetHandle target_;
        graphics::Extent2D extent_{};
        uint64_t generation_{};
    };
}
