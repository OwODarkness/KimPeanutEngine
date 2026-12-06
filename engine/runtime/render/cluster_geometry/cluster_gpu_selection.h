#pragma once
#include <memory>
#include <span>
#include <string>
#include "cluster_residency.h"
#include "render/render_pass_declaration.h"

namespace kpengine::render
{
    class FrameContext;
    class RenderTarget;
    class PreparedRenderAssetCatalog;
    class SubmittedTransformHistory;
    class MaterialSystem;
    class RenderResourceResolver;
    struct ClusterGpuStatus
    {
        bool ready = false;
        uint64_t scratch_bytes = 0, instances = 0, bins = 0, indirect_calls = 0, frame = 0;
        uint64_t selected_clusters = 0, selected_triangles = 0, rescue_instances = 0;
        uint64_t comparison_request = 0, comparison_frame = 0, compared_instances = 0;
        std::string comparison = "idle", diagnostic;
    };
    struct ClusterGpuPacket
    {
        graphics::GeometryView geometry;
        graphics::BufferHandle commands, instances, records;
        uint32_t first_command = 0, command_count = 0;
        uint64_t generation = 0;
        size_t instance_bytes = 0, record_bytes = 0;
    };
    class ClusterGpuSelection
    {
      public:
        ClusterGpuSelection();
        ~ClusterGpuSelection();
        void RegisterPasses(NativePipelinePassCatalog &);
        static std::shared_ptr<const data::PipelineArtifact>
            AugmentPipeline(std::shared_ptr<const data::PipelineArtifact>);
        bool Prepare(graphics::RenderBackend &, const PreparedRenderAssetCatalog &, RenderResourceResolver &,
                     MaterialSystem &, FrameContext &, std::span<const MeshProxy>, const RenderCamera &,
                     const ClusterReferenceSettings &, const SubmittedTransformHistory &);
        bool Ready() const;
        bool Comparing() const;
        std::span<const graphics::BufferHandle> Buffers(RenderFrameResourceRole) const;
        RenderTarget *DiagnosticTarget() const;
        graphics::RenderTargetDesc DiagnosticDesc() const;
        const ClusterGpuPacket *Find(RenderableHandle, uint32_t section) const;
        ClusterGpuStatus Status() const;
        void Cleanup(graphics::RenderBackend &);

      private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
} // namespace kpengine::render
