#pragma once
#include <unordered_map>
#include <memory>
#include "asset/cluster_geometry_cache.h"
#include "graphics/backend/common/render_backend.h"
#include "render/render_camera.h"
#include "render/render_world/mesh_proxy.h"
#include "resource/cluster_cut.h"

namespace kpengine::render
{
    struct ClusterReferenceSettings
    {
        enum class Mode
        {
            Source,
            Full,
            Flat,
            Bvh,
            Gpu
        };
        Mode mode = Mode::Source;
        double threshold = 1;
        uint64_t resident_budget = 512ull << 20, scratch_budget = 64ull << 20, revision = 0;
        bool fail_upload = false, reload = false;
        bool frustum_culling=true, gpu_full_detail=false, fail_reset=false;
        uint32_t queue_limit=UINT32_MAX, command_limit=UINT32_MAX;
        uint64_t comparison_request=0;
    };
    struct ClusterReferenceStatus
    {
        uint64_t resident_bytes = 0, retired_bytes = 0, scratch_bytes = 0, selected_clusters = 0,
                 selected_triangles = 0;
        uint64_t admitted_instances = 0, fallback_instances = 0, generation = 0, oracle_builds = 0;
        uint64_t command_capacity = 0, node_capacity = 0;
        std::string diagnostic;
    };
    struct ClusterReferenceDraw
    {
        graphics::GeometryView geometry;
        graphics::BufferHandle metadata;
        uint64_t metadata_bytes=0;
        std::array<uint32_t,4> metadata_words{};
        std::shared_ptr<const resource::ClusterProduct> product;
        std::vector<uint32_t> clusters;
        resource::ClusterCutView view;
        uint64_t generation = 0;
        struct Bin
        {
            uint32_t section = 0;
            uint64_t first_command = 0, capacity = 0;
            MaterialInstanceHandle material;
        };
        std::vector<Bin> bins;
    };
    class ClusterResidency
    {
      public:
        explicit ClusterResidency(graphics::RenderBackend &backend) : backend_(backend) {}
        void Register(graphics::MeshHandle, const asset::ClusterCacheLoad &);
        void Prepare(std::span<const MeshProxy>, const RenderCamera &, graphics::Extent2D,
                     const ClusterReferenceSettings &);
        const ClusterReferenceDraw *Find(RenderableHandle) const;
        const ClusterReferenceStatus &Status() const
        {
            return status_;
        }
        bool Active() const
        {
            return settings_.mode != ClusterReferenceSettings::Mode::Source &&
                   backend_.GetCapabilities().SupportsComputeIndirect();
        }
        void Cleanup();

      private:
        struct Generation
        {
            asset::ClusterCacheLoad source, pending;
            std::array<graphics::BufferHandle, 3> buffers{};
            uint64_t bytes = 0, generation = 0;
            std::array<uint32_t,4> metadata_words{};
            uint64_t attempted_revision = UINT64_MAX;
        };
        struct Retired
        {
            Generation value;
            uint64_t serial = 0;
        };
        bool Upload(Generation &, const ClusterReferenceSettings &);
        void Release(Generation &);
        void Collect();
        graphics::RenderBackend &backend_;
        std::unordered_map<graphics::MeshHandle, Generation> residents_;
        std::vector<Retired> retired_;
        std::unordered_map<RenderableHandle, ClusterReferenceDraw> draws_;
        graphics::BufferHandle scratch_;
        uint64_t scratch_capacity_ = 0, next_generation_ = 0;
        struct RetiredScratch
        {
            graphics::BufferHandle buffer;
            uint64_t serial = 0, bytes = 0;
        };
        std::vector<RetiredScratch> retired_scratch_;
        ClusterReferenceSettings settings_;
        ClusterReferenceStatus status_;
    };
} // namespace kpengine::render
