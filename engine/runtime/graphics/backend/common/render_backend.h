#ifndef KPENGINE_RUNTIME_GRAPHICS_RENDER_BACKEND_H
#define KPENGINE_RUNTIME_GRAPHICS_RENDER_BACKEND_H

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "base/base.h"
#include "delegate/event_dispatcher.h"
#include "editor_presentation_bridge.h"
#include "math/math_header.h"
#include "api.h"
#include "buffer_types.h"
#include "bindless_texture.h"
#include "command_recorder.h"
#include "graphics_capabilities.h"
#include "mesh.h"
#include "pipeline_types.h"
#include "profile_counters.h"
#include "resource_binding.h"
#include "ray_tracing.h"
#include "render_target.h"
#include "render_target_readback.h"
#include "sampler.h"
#include "texture.h"
#include "platform/gpu_stats_sampler.h"

namespace kpengine::graphics
{

    // Graphics accepts caller-owned timing IDs and assigns query slots during
    // backend initialization. The upper bound is a backend resource limit.
    inline constexpr size_t kMaxGpuProfilePasses = 256;

    struct GpuProfileTiming
    {
        uint32_t pass_id = 0;
        uint64_t nanoseconds = 0;
        uint64_t cpu_frame = 0;
        uint64_t plan_generation = 0;
        uint64_t submission_serial = 0;
        bool frame_complete = false;
    };

    struct BackendProfileCounters
    {
        uint64_t descriptor_sets_created = 0;
        uint64_t descriptor_pools_created = 0;
        uint64_t descriptor_searches = 0;
        uint64_t descriptor_allocations = 0;
        uint64_t descriptor_updates = 0;
        double cpu_fence_wait_ms = 0.0;
        double cpu_acquire_wait_ms = 0.0;
        double cpu_queue_present_ms = 0.0;
        RayTracingResourceProfileCounters ray_tracing;
        double descriptor_search_cpu_ms = 0.0;
        double descriptor_allocation_cpu_ms = 0.0;
        double descriptor_update_cpu_ms = 0.0;
        CommandRecorderProfileCounters recorder;
    };

    struct Extent2D
    {
        uint32_t width = 0;
        uint32_t height = 0;
    };

    enum class GpuProfilePreparation : uint8_t
    { Ready, Unsupported, CapacityExceeded, RingBusy, InactiveFrame, AlreadyPrepared };

    inline const char *GpuProfilePreparationName(GpuProfilePreparation state) noexcept
    {
        switch (state)
        {
        case GpuProfilePreparation::Ready: return "pending";
        case GpuProfilePreparation::Unsupported: return "unsupported";
        case GpuProfilePreparation::CapacityExceeded: return "capacity_exceeded";
        case GpuProfilePreparation::RingBusy: return "query_ring_busy";
        case GpuProfilePreparation::InactiveFrame: return "inactive_frame";
        case GpuProfilePreparation::AlreadyPrepared: return "frame_already_prepared";
        }
        return "unsupported";
    }

    struct GpuProfileFrame
    {
        std::vector<uint32_t> ids;
        std::vector<bool> begun, ended;
        uint64_t cpu_frame = 0, generation = 0, submission_serial = 0;
        bool active = false;
    };

    class RenderBackend
    {
    public:
        static std::unique_ptr<RenderBackend> CreateGraphicsBackEnd(GraphicsAPIType backend_type);

        virtual GpuProfilePreparation PrepareGpuProfileFrame(uint64_t, uint64_t,
                                            std::span<const uint32_t>) { return GpuProfilePreparation::Unsupported; }
        virtual uint64_t GetLastSubmittedSerial() const noexcept { return 0; }
        virtual uint64_t GetCompletedSubmissionSerial() const noexcept { return 0; }
        bool ConfigureGpuProfilePasses(std::span<const uint32_t> pass_ids);
        std::span<const uint32_t> GetConfiguredGpuProfilePasses() const noexcept
        {
            return gpu_profile_pass_ids_;
        }

    public:
        virtual void Initialize(WindowHandle native_window) = 0;
        virtual PipelineHandle CreatePipelineResource(const PipelineDesc &pipeline_desc) = 0;
        virtual PipelineHandle CreateComputePipelineResource(const ComputePipelineDesc &) { return {}; }
        // Caller must retire submitted users before destroying pipelines or buffers.
        virtual bool DestroyPipelineResource(PipelineHandle handle) = 0;
        virtual MeshHandle CreateMesh(const data::MeshData &data) = 0;
        virtual bool DestroyMesh(MeshHandle handle) = 0;
        // Returns API-neutral triangle inputs for a Graphics-owned AS build.
        // The backend resolves mesh storage; Render never reaches through a
        // MeshResource or receives a native buffer address.
        virtual std::vector<RayTracingGeometryDesc> GetRayTracingGeometry(
            MeshHandle mesh)
        {
            (void)mesh;
            return {};
        }
        virtual TextureHandle CreateTexture(const data::TextureData &data,
                                            const TextureSettings &settings) = 0;
        virtual bool DestroyTexture(TextureHandle handle) = 0;
        // Allocator range bytes; unsupported measurements remain absent.
        virtual std::optional<uint64_t> GetTextureAllocationBytes(TextureHandle) { return std::nullopt; }
        virtual SamplerHandle CreateSampler(const SamplerSettings &settings) = 0;
        virtual bool DestroySampler(SamplerHandle handle) = 0;
        virtual RenderTargetHandle CreateRenderTarget(const RenderTargetDesc &desc) = 0;
        virtual bool DestroyRenderTarget(RenderTargetHandle handle) = 0;
        // Acquires a render target for a bounded use, described rather than
        // owned by the caller. Graphics owns the physical object and may hand
        // back one released earlier with the same description, but only once the
        // submitted work that referenced it has completed -- a caller must not
        // assume the contents it left behind are still there. Release returns it
        // to the pool rather than destroying it.
        virtual RenderTargetHandle AcquireTransientRenderTarget(const RenderTargetDesc &desc) = 0;
        virtual void ReleaseTransientRenderTarget(RenderTargetHandle handle) = 0;
        // Drops the reusable transient targets, so a description change -- a
        // resize -- does not leave the previous size pooled for the rest of the
        // session. Targets still outstanding or awaiting a submission are left
        // for a later call. Call only where submitted work is already safe.
        virtual void DiscardTransientRenderTargets() = 0;
        virtual TextureHandle GetRenderTargetColor(RenderTargetHandle handle) = 0;
        // Returns an invalid handle when the target has no depth attachment or
        // the color index is out of range.
        virtual TextureHandle GetRenderTargetColorAttachment(RenderTargetHandle handle,
                                                             uint32_t index) = 0;
        virtual TextureHandle GetRenderTargetDepthAttachment(RenderTargetHandle handle) = 0;
        // Returns depth only when the target was created with shader-readable
        // depth. Callers intending to sample a target must use this accessor.
        virtual TextureHandle GetRenderTargetSampledDepthAttachment(
            RenderTargetHandle handle) = 0;
        virtual RenderTargetView GetRenderTargetView(RenderTargetHandle handle) = 0;
        virtual IRenderTargetReadback *GetRenderTargetReadback() { return nullptr; }
        virtual DescriptorSetHandle CreateResourceBindingSet(
            PipelineHandle pipeline, const ResourceBindingSetDesc &desc) = 0;
        virtual bool DestroyResourceBindingSet(DescriptorSetHandle handle) = 0;
        // Optional sampled-texture table. The default records no slot so a
        // backend that has not enabled the full common contract cannot expose
        // a partial native bindless feature.
        virtual BindlessTextureHandle AcquireBindlessTexture(TextureHandle texture,
                                                              SamplerHandle sampler)
        {
            (void)texture;
            (void)sampler;
            return {};
        }
        virtual bool ReleaseBindlessTexture(BindlessTextureHandle handle)
        {
            (void)handle;
            return false;
        }
        virtual void BindResourceBindingSet(PipelineHandle pipeline,
                                            DescriptorSetHandle handle) = 0;
        // Event-driven hosts yield while a frame slot or a lost device is unavailable.
        virtual bool IsFrameReady() { return true; }
        virtual uint64_t GetDeviceGeneration() const noexcept { return 1; }
        virtual void BeginFrame() = 0;
        // Optional frame instrumentation. The pass identifier is owned by
        // Render; Graphics only records the pair on the active command stream.
        virtual void BeginGpuProfilePass(uint32_t pass_id) { (void)pass_id; }
        virtual void EndGpuProfilePass(uint32_t pass_id) { (void)pass_id; }
        virtual std::vector<GpuProfileTiming> ConsumeCompletedGpuProfileTimings()
        {
            return {};
        }
        virtual const char *GetPresentModeName() const { return "unknown"; }
        virtual BackendProfileCounters GetBackendProfileCounters() const { return {}; }
        // Optional backend validation diagnostic. A value means that the
        // backend observed a runtime API validation failure during this session.
        // Native validation objects remain below the backend boundary.
        virtual std::optional<std::string> GetValidationDiagnostic() const { return std::nullopt; }
        virtual CommandRecorder *GetCommandRecorder() = 0;
        // Borrowed, frame-stable TLAS selected by the Graphics owner. An
        // invalid handle means the backend must use the authored raster fallback.
        virtual AccelerationStructureHandle GetActiveTopLevelAccelerationStructure() const
        {
            return {};
        }
        virtual RayTracingResourceOwner *GetRayTracingResourceOwner() { return nullptr; }
        virtual void EndFrame() = 0;
        virtual GraphicsAPIType GetGraphicsAPI() const = 0;
        // Borrowed bridge. The backend owns it and invalidates it during
        // backend teardown; Editor UI must shut down first.
        virtual IEditorPresentationBridge *GetEditorPresentationBridge() = 0;
        const GraphicsCapabilities &GetCapabilities() const { return capabilities_; }
        virtual BufferHandle CreateUniformBuffer(uint32_t size) = 0;
        virtual void *MapUniformBuffer(BufferHandle handle, size_t size) = 0;
        virtual BufferHandle CreateBuffer(const BufferDesc &desc,
                                          std::span<const std::byte> initial_data) = 0;
        virtual bool WriteFrameBuffer(BufferHandle buffer, size_t offset,
                                      std::span<const std::byte> data) = 0;
        // Render marks CPU writes so a backend with a staged mapped-buffer
        // implementation can upload only the ranges consumed by the frame.
        // Persistently mapped backends do not need to do anything here.
        virtual void MarkUniformBufferRangeWritten(BufferHandle handle,
                                                    size_t offset, size_t size)
        {
            (void)handle;
            (void)offset;
            (void)size;
        }
        virtual uint32_t GetCurrentFrameIndex() const = 0;
        virtual uint32_t GetFramesInFlight() const = 0;
        virtual size_t GetUniformBufferAlignment() const = 0;
        virtual Extent2D GetRenderExtent() const = 0;
        // Format used by the backend-owned window presentation attachment.
        // Offscreen Render targets keep their own explicit formats.
        virtual TextureFormat GetPresentationColorFormat() const
        {
            return TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM;
        }
        // Current process: busiest engine utilization and OS local memory usage/budget.
        virtual GpuStats GetGpuStats() const { return gpu_stats_sampler_ ? gpu_stats_sampler_->Sample() : GpuStats{}; }
        virtual std::optional<float> GetGpuUsagePercent() const { return GetGpuStats().usage_percent; }
        // Call only at a render-system ownership boundary before replacing GPU
        // resources shared by previously submitted frames.
        virtual void WaitIdle() = 0;
        virtual void Cleanup() = 0;
        void BindWindowResize(EventDispatcher<ResizeEvent> &dispatcher);

    public:
        // bytes
        virtual BufferHandle CreateVertexBuffer(std::span<const std::byte> data) = 0;
        virtual BufferHandle CreateIndexBuffer(std::span<const std::byte> data) = 0;
        virtual bool DestroyBufferResource(BufferHandle) = 0;

    protected:
        void FinalizeGpuProfilePassConfiguration() noexcept
        {
            gpu_profile_pass_configuration_finalized_ = true;
        }
        std::vector<uint32_t> gpu_profile_pass_ids_;
        bool gpu_profile_pass_configuration_finalized_ = false;
        virtual void FramebufferResizeCallback(const ResizeEvent &event);

        void RecordDescriptorSetCreated(bool pool_created) noexcept
        {
            ++profile_counters_.descriptor_sets_created;
            if (pool_created)
            {
                ++profile_counters_.descriptor_pools_created;
            }
        }
        void ResetBackendProfileCounters() noexcept { profile_counters_ = {}; }

        void AccumulateCommandRecorderProfileCounters(
            const CommandRecorder *recorder) noexcept
        {
            if (recorder)
            {
                profile_counters_.recorder = recorder->GetProfileCounters();
            }
        }

        void AccumulateDescriptorProfileCounters(
            const DescriptorProfileCounters &counters) noexcept
        {
            profile_counters_.descriptor_searches += counters.searches;
            profile_counters_.descriptor_allocations += counters.allocations;
            profile_counters_.descriptor_updates += counters.updates;
            profile_counters_.descriptor_search_cpu_ms += counters.search_cpu_ms;
            profile_counters_.descriptor_allocation_cpu_ms += counters.allocation_cpu_ms;
            profile_counters_.descriptor_update_cpu_ms += counters.update_cpu_ms;
        }

    public:
        RenderBackend() = default;
        virtual ~RenderBackend() = default;
        RenderBackend(const RenderBackend &) = delete;
        RenderBackend &operator=(const RenderBackend &) = delete;

    protected:
        void InitializeGpuTelemetry();
        std::unique_ptr<GpuStatsSampler> gpu_stats_sampler_;
        int width_ = 0;
        int height_ = 0;
        GraphicsCapabilities capabilities_{};
        BackendProfileCounters profile_counters_{};
    };
}

#endif
