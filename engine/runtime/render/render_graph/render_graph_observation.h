#pragma once

#include <deque>
#include <span>
#include <memory>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "render_graph.h"
#include "render_graph_frame.h"
#include "graphics/backend/common/profile_counters.h"

namespace kpengine::graphics { struct GpuProfileTiming; }

namespace kpengine::render
{
    struct GraphObservationDependency
    {
        uint32_t producer_token = 0;
        RenderGraphDependencyKind kind = RenderGraphDependencyKind::ContentRead;
        std::string resource_id;
        std::string source_field;
    };

    struct GraphObservationUse
    {
        std::string resource_id;
        RenderGraphAccess access = RenderGraphAccess::Read;
        RenderGraphUsage usage = RenderGraphUsage::Undefined;
        RenderGraphStage stage = RenderGraphStage::None;
        RenderGraphAttachmentScope scope;
        RenderGraphAttachmentOp attachment_op = RenderGraphAttachmentOp::None;
    };

    struct GraphObservationPass
    {
        uint32_t token = 0;
        std::string instance_id;
        std::string name;
        std::string type_id;
        uint32_t type_version = 1;
        std::string source_file;
        std::string source_symbol;
        uint32_t source_line = 0;
        std::vector<std::string> tags;
        std::string condition_expression;
        bool enabled = true;
        bool live = true;
        bool side_effect = false;
        bool external = false;
        bool terminal = false;
        bool required = true;
        bool retained_external_reads = false;
        std::optional<std::size_t> execution_index;
        std::optional<uint64_t> user_key;
        std::vector<GraphObservationUse> uses;
        std::vector<GraphObservationUse> transitions;
        std::vector<GraphObservationDependency> dependencies;
        std::vector<GraphMetricDescriptor> metrics;
        std::string source_pointer;
        std::string instantiation_chain, source_revision, bundle_revision, selected_root, selection_provenance;
        uint64_t renderer_context_id = 0;
        std::string binding_provenance;
        std::string configuration_hash;
    };

    struct GraphObservationResource
    {
        std::string id;
        std::string name;
        uint32_t kind = 0;
        uint32_t resource = 0;
        uint32_t version = 0;
        RenderGraphResourceLifetime lifetime = RenderGraphResourceLifetime::Imported;
        bool imported = false;
        bool frame_extent = false;
        uint32_t frame_extent_shift = 0;
        std::optional<uint32_t> producer_token;
        std::optional<std::size_t> first_use;
        std::optional<std::size_t> last_use;
        std::optional<graphics::RenderTargetDesc> texture;
        std::optional<graphics::BufferDesc> buffer;
        std::vector<std::string> exports;
    };

    struct RenderGraphObservationCatalog
    {
        uint32_t schema_version = 1;
        uint64_t generation = 0;
        std::string definition_hash;
        std::vector<GraphObservationPass> passes;
        std::vector<GraphObservationResource> resources;
        std::vector<uint32_t> execution_order;
    };

    struct GraphPassObservation
    {
        uint32_t token = 0;
        RenderGraphPassOutcome outcome = RenderGraphPassOutcome::NotInPlan;
        std::optional<double> cpu_time_ms;
        double cpu_prepare_ms = 0.0;
        double cpu_transition_ms = 0.0;
        double cpu_attachment_ms = 0.0;
        double cpu_record_ms = 0.0;
        double cpu_teardown_ms = 0.0;
        std::optional<double> gpu_time_ms;
        std::string gpu_availability = "pending";
        bool work_available = false;
        bool counter_reset = false;
        graphics::CommandRecorderProfileCounters work;
        std::string diagnostic;
        std::vector<GraphMetricValue> metrics;
    };

    struct GraphResourceObservation
    {
        std::string id;
        uint32_t physical_group = 0;
        bool bound = false;
        std::optional<uint64_t> estimated_bytes;
        std::optional<uint64_t> allocation_bytes;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    struct RenderGraphObservationArchive;

    struct RenderGraphObservationFrame
    {
        std::shared_ptr<const RenderGraphObservationCatalog> catalog;
        std::string mode;
        std::string graphics_api;
        uint32_t viewport_width = 0, viewport_height = 0;
        uint64_t cpu_frame = 0;
        uint64_t submission_serial = 0;
        bool frame_succeeded = false;
        bool gpu_complete = false;
        std::string gpu_coverage = "unsupported";
        std::string failure_stage;
        std::string diagnostic;
        std::vector<GraphPassObservation> passes;
        std::vector<GraphResourceObservation> resources;
        double observation_cpu_ms = 0.0;
        uint64_t dropped_gpu_frames = 0;
        std::optional<uint64_t> unique_estimated_bytes;
        std::optional<uint64_t> unique_allocation_bytes;
        std::optional<double> gpu_scope_sum_ms;
        std::optional<double> cpu_scope_sum_ms;
        std::shared_ptr<const RenderGraphObservationArchive> archive;
    };

    struct RenderGraphObservationArchive
    {
        struct Entry
        {
            std::shared_ptr<const RenderGraphObservationFrame> frame;
            uint32_t token = 0;
            RenderGraphPassOutcome outcome = RenderGraphPassOutcome::NotInPlan;
        };
        std::vector<Entry> entries;
        uint64_t evictions = 0;
    };

    std::string GraphResourceId(uint32_t kind, uint32_t resource, uint32_t version);
    GraphObservationPass DescribeGraphPass(const RenderGraphPassDesc &description, uint32_t token);
    void FinalizeObservationCatalog(RenderGraphObservationCatalog &catalog);
    const GraphPassObservation *FindGraphPass(
        const RenderGraphObservationFrame &frame, std::string_view instance_id);
    std::optional<double> SumGraphGpuTimes(const RenderGraphObservationFrame &frame,
                                         std::string_view tag = {});

    class RenderGraphObservationCollector
    {
    public:
        static constexpr std::size_t kPendingFrameCapacity = 8;
        static constexpr std::size_t kArchiveCapacity = 256;
        std::shared_ptr<const RenderGraphObservationFrame> Publish(
            RenderGraphObservationFrame frame, std::span<const graphics::GpuProfileTiming> timings,
            uint64_t submission_serial);
        void Reset();
        std::shared_ptr<const RenderGraphObservationFrame> LastFailure() const noexcept { return last_failure_; }

    private:
        std::deque<RenderGraphObservationFrame> pending_;
        std::shared_ptr<const RenderGraphObservationFrame> published_;
        uint64_t dropped_gpu_frames_ = 0;
        std::shared_ptr<const RenderGraphObservationFrame> last_failure_;
        struct ArchivedOutcome
        {
            RenderGraphObservationArchive::Entry entry;
            uint64_t sequence = 0;
        };
        std::map<std::pair<std::string, RenderGraphPassOutcome>, ArchivedOutcome> archive_;
        uint64_t archive_sequence_ = 0, archive_evictions_ = 0;
        void Archive(std::shared_ptr<const RenderGraphObservationFrame> frame);
        std::shared_ptr<const RenderGraphObservationFrame> WithArchive(
            const std::shared_ptr<const RenderGraphObservationFrame> &frame) const;
    };
}
