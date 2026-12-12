#pragma once

#include "render/passes/fullscreen_pass_resources.h"
#include "render/passes/particle_pass.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

namespace kpengine::render
{
    class ClusteredLighting;
    class FrameContext;
    class PreparedRenderAssetCatalog;

    // The caller owns the 9x9 RGBA16F target and retires this fixture after its final submission.
    class ShaderUnitCases final
    {
    public:
        static constexpr uint32_t kExtent = 9;
        ShaderUnitCases() = default;
        ShaderUnitCases(const ShaderUnitCases &) = delete;
        ShaderUnitCases &operator=(const ShaderUnitCases &) = delete;

        static uint32_t StepCount(std::string_view case_id) noexcept;
        static nlohmann::json Describe();
        bool Prepare(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets,
                     std::string_view case_id, std::string &error);
        bool Prepare(graphics::RenderBackend &backend, data::ShaderData &vertex, data::ShaderData &fragment,
                     std::string_view case_id, std::string &error);
        bool Record(FrameContext &frame, graphics::CommandRecorder &recorder, uint32_t step, std::string &error);
        bool RecordClustered(FrameContext &frame, graphics::CommandRecorder &recorder,
                             const ClusteredLighting &clusters, uint32_t phase, std::string &error);
        nlohmann::json Evaluate(uint32_t step, std::span<const uint8_t> rgba16f) const;
        void Cleanup(graphics::RenderBackend &backend);

    private:
        bool CreateInputs(graphics::RenderBackend &backend);
        bool BindLighting(FrameContext &frame, std::span<const std::byte> payload, uint32_t phase,
                          graphics::ResourceBindingSetDesc &bindings) const;
        bool BindGi(FrameContext &frame, uint32_t step, graphics::ResourceBindingSetDesc &bindings) const;
        bool Draw(FrameContext &frame, graphics::CommandRecorder &recorder,
                  const graphics::ResourceBindingSetDesc &desc, std::string &error);

        FullscreenPassResources fullscreen_;
        ParticlePass particles_;
        graphics::PipelineHandle pipeline_{};
        std::array<graphics::TextureHandle, 6> textures_{};
        std::string_view case_id_;
        std::string shader_hash_;
    };
}
