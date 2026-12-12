#pragma once

#include "render/passes/screen_space_ao_pass.h"
#include "render/passes/fullscreen_pass_resources.h"
#include <array>
#include <span>
#include <string>
#include <vector>

namespace kpengine::render
{
    // Native row order is retained across a same-device round trip.
    class FrozenAo final
    {
    public:
        bool Prepare(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets,
                     uint32_t width, uint32_t height, std::array<std::vector<uint8_t>, 4> &planes);
        bool Record(FrameContext &frame, graphics::CommandRecorder &recorder, bool radius_one);
        void Cleanup(graphics::RenderBackend &backend);
        std::span<const float> Depth() const { return depth_; }
        std::span<const uint8_t> Reference() const { return reference_; }
        const std::string &ProgramHash(bool radius_one) const { return hashes_[radius_one]; }
    private:
        std::vector<uint8_t> reference_;
        std::vector<float> depth_;
        std::array<graphics::TextureHandle, 3> textures_{};
        std::array<ScreenSpaceAoPass, 2> filters_;
        std::array<std::string, 2> hashes_;
        FullscreenPassResources fullscreen_;
    };
}
