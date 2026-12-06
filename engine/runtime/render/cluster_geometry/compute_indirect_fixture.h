#pragma once

#include <memory>
#include <string>
#include <cstdint>

namespace kpengine::graphics { class RenderBackend; }
namespace kpengine::render
{
    class PreparedRenderAssetCatalog;
    class RenderResourceResolver;
    struct ComputeIndirectFixtureStatus
    {
        std::string state = "idle", mode, diagnostic;
        uint64_t attempt = 0;
        uint32_t green_pixels = 0, other_pixels = 0, live_resources = 0;
        bool supported = false;
    };

    class ComputeIndirectFixture
    {
    public:
        ComputeIndirectFixture();
        ~ComputeIndirectFixture();
        bool Request(std::string mode);
        ComputeIndirectFixtureStatus Status() const;
        void Tick(graphics::RenderBackend &, const PreparedRenderAssetCatalog &,
                  RenderResourceResolver &, uint64_t frame);
        // Caller has completed submitted work and drained readbacks.
        void Cleanup(graphics::RenderBackend &);
    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
