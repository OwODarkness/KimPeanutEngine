#ifndef KPENGINE_TEST_SUPPORT_FAKE_RENDER_BACKEND_H
#define KPENGINE_TEST_SUPPORT_FAKE_RENDER_BACKEND_H

#include <unordered_map>

// Shared graphics backend test double.
//
// Extracted from render_system_test.cpp once the Live2D renderer needed to
// drive Live2DRenderer::Initialize -- and therefore ResizeOutput and the
// shutdown handle release -- without a GPU. It is shared deliberately rather
// than copied: the probe counters are the assertion surface for both callers,
// and two copies would drift. The double mints valid handles for every
// resource a renderer creates and records what happened in BackendProbe, so a
// test asserts on the fake's ledger instead of on a rendered image.

#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "data/texture.h"
#include "graphics/backend/common/command_recorder.h"
#include "graphics/backend/common/render_backend.h"

namespace kpengine::test
{
    struct TargetRecord
    {
        std::string name;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    struct BackendProbe
    {
        graphics::RayTracingResourceOwner *ray_tracing_owner = nullptr;
        GpuStats gpu_stats;
        uint64_t completed_submission_serial = 0;
        bool fail_initialize = false;
        bool fail_submission = false;
        bool fail_pipeline_creation = false;
        bool fail_pipeline_binding = false;
        bool fail_resource_binding = false;
        std::unordered_map<graphics::DescriptorSetHandle, graphics::RayTracingResourceBindingSetDesc> ray_binding_descriptions;
        bool fail_uniform_mapping = false;
        bool fail_render_target = false;
        int fail_render_target_after = -1;
        bool fail_texture_creation = false;
        bool fail_mesh_creation = false;
        bool fail_sampler_creation = false;
        int fail_sampler_creation_after = -1;
        bool missing_command_recorder = false;
        bool fail_render_target_usage = false;
        bool fail_buffer_usage = false;
        bool fail_storage_write = false;
        GraphicsAPIType graphics_api = GraphicsAPIType::GRAPHICS_API_OPENGL;
        bool throw_storage_create = false;
        size_t fail_storage_above_bytes = SIZE_MAX;
        int storage_create_count = 0, buffer_destroy_count = 0;
        std::unordered_map<graphics::BufferHandle, std::vector<std::byte>> storage_payloads;
        bool fail_acceleration_structure_usage = false;
        bool fail_begin_render_target = false;
        int fail_transient_acquire_after = -1;
        std::vector<std::string> events;
        std::vector<TargetRecord> targets;
        struct PipelineRecord
        {
            std::vector<TextureFormat> color_attachment_formats;
            std::vector<std::vector<graphics::DescriptorBindingDesc>> descriptor_binding_descs;
        };
        std::vector<PipelineRecord> pipelines;
        // Extent this double reports. Defaults to the value the render tests
        // were written against; a caller that drives extent-sensitive code sets
        // it explicitly instead of relying on the default.
        graphics::Extent2D render_extent{320u, 200u};
        int wait_idle_count = 0;
        int cleanup_count = 0;
        int readback_count = 0;
        int texture_create_count = 0;
        int pipeline_create_count = 0;
        int pipeline_destroy_count = 0;
        int mesh_create_count = 0;
        int mesh_destroy_count = 0;
        int sampler_create_count = 0;
        int sampler_destroy_count = 0;
        int render_target_destroy_count = 0;
        int transient_acquire_count = 0;
        int transient_release_count = 0;
        int render_target_begin_count = 0;
        std::vector<graphics::RenderTargetHandle> begun_targets;
        std::vector<std::pair<graphics::RenderTargetHandle, graphics::RenderTargetLoadOp>> color_load_overrides;
        int render_target_end_count = 0;
        int descriptor_set_create_count = 0;
        std::vector<graphics::ResourceBindingSetDesc> resource_binding_snapshots;
        graphics::DescriptorSetHandle last_bound_set;
        graphics::DynamicUniformOffsets last_dynamic_offsets;
        std::unordered_map<graphics::DescriptorSetHandle, graphics::ResourceBindingSetDesc> binding_descriptions;
        std::vector<graphics::ResourcePipelineStage> requirement_stages;
        struct TargetUsageRecord
        {
            graphics::RenderTargetHandle target;
            graphics::ResourceUsage usage = graphics::ResourceUsage::Undefined;
            graphics::RenderTargetAttachmentScope scope{};
        };
        std::vector<TargetUsageRecord> target_usage_requirements;
        std::vector<std::pair<graphics::BufferHandle, graphics::ResourceUsage>>
            buffer_usage_requirements;
        std::vector<std::pair<graphics::AccelerationStructureHandle, graphics::ResourceUsage>>
            acceleration_structure_usage_requirements;
        std::vector<std::array<uint32_t, 4>> environment_binding_snapshots;
        // Viewports the recorder was given, in submission order. A caller that
        // resizes its output asserts the last entry to prove the frame it
        // recorded actually used the new extent, rather than only that the
        // extent was changed somewhere.
        std::vector<graphics::Viewport> viewports;
        int draw_count = 0;
        uint64_t submitted_serial=0;
        bool compute_supported = false;
        int compute_dispatch_count = 0, indirect_dispatch_count = 0, indirect_draw_count = 0;
    };

    class FakeReadback final : public graphics::IRenderTargetReadback
    {
    public:
        explicit FakeReadback(BackendProbe &probe) : probe_(probe) {}

        bool EnqueueRenderTargetReadback(graphics::RenderTargetReadbackRequest request,
                                         graphics::RenderTargetReadbackCallback on_completed) override
        {
            ++probe_.readback_count;
            probe_.events.push_back("readback");
            if (!request.IsValid() || !on_completed)
            {
                return false;
            }
            graphics::CapturedImage image{};
            image.width = 1;
            image.height = 1;
            image.frame_number = request.frame_number;
            image.rgba8_pixels = {0, 0, 0, 255};
            on_completed({graphics::RenderTargetReadbackStatus::Captured,
                          std::move(image), {}});
            return true;
        }

        void CollectCompletedReadbacks() override {}

        void DrainPendingReadbacks(std::string diagnostic) override
        {
            (void)diagnostic;
            probe_.events.push_back("drain_readbacks");
        }

    private:
        BackendProbe &probe_;
    };

    class FakeBackend;

    class FakeCommandRecorder final : public graphics::CommandRecorder
    {
    public:
        explicit FakeCommandRecorder(FakeBackend &backend) : backend_(backend) {}
        bool HasProfileCounters() const noexcept override { return true; }
        graphics::CommandRecorderProfileCounters GetProfileCounters() const override { return counters_; }
        void ResetProfileCounters() { counters_ = {}; }

        bool BeginRenderTarget(graphics::RenderTargetHandle target) override;
        bool BeginRenderTargetWithColorLoad(graphics::RenderTargetHandle target,
                                            graphics::RenderTargetLoadOp load) override;
        bool BeginPresentation(const std::array<float, 4> *) override { return true; }
        void EndRenderTarget() override;
        bool RequireRenderTargetUsage(graphics::RenderTargetHandle target,
                                      graphics::ResourceUsage usage,
                                      graphics::RenderTargetAttachmentScope scope) override;
        bool RequireBufferUsage(graphics::BufferHandle buffer,
                                graphics::ResourceUsage usage) override;
        bool RequireAccelerationStructureUsage(
            graphics::AccelerationStructureHandle handle,
            graphics::ResourceUsage usage) override;
        bool BindPipeline(graphics::PipelineHandle) override;
        bool BindComputePipeline(graphics::PipelineHandle) override;
        bool DispatchCompute(const graphics::DispatchArguments &) override;
        bool DispatchComputeIndirect(graphics::BufferHandle, size_t) override;
        bool DrawIndexedIndirect(graphics::BufferHandle, size_t, uint32_t, uint32_t) override;
        const graphics::ResourceBindingSetDesc *GetResourceBindings(graphics::DescriptorSetHandle handle) const override;
        const graphics::RayTracingResourceBindingSetDesc *GetRayTracingBindings(graphics::DescriptorSetHandle handle) const override;
        bool BindRayTracingResourceBindings(graphics::DescriptorSetHandle) override { return true; }
        bool DispatchRays(const graphics::RayTracingDispatchDesc &) override { return true; }
        bool RequireRenderTargetUsage(graphics::RenderTargetHandle target, graphics::ResourceUsage usage,
                                      graphics::RenderTargetAttachmentScope scope,
                                      graphics::ResourcePipelineStage stage) override
        {
            RecordStage(stage);
            return RequireRenderTargetUsage(target, usage, scope);
        }
        bool RequireBufferUsage(graphics::BufferHandle buffer, graphics::ResourceUsage usage,
                                graphics::ResourcePipelineStage stage) override
        {
            RecordStage(stage);
            return RequireBufferUsage(buffer, usage);
        }
        bool RequireAccelerationStructureUsage(graphics::AccelerationStructureHandle handle,
                                               graphics::ResourceUsage usage,
                                               graphics::ResourcePipelineStage stage) override
        {
            RecordStage(stage);
            return RequireAccelerationStructureUsage(handle, usage);
        }
        void BindMesh(graphics::MeshHandle) override {}
        bool BindGeometry(const graphics::GeometryView &) override { return true; }
        bool BindResourceBindings(graphics::PipelineHandle, graphics::DescriptorSetHandle,
                                  const graphics::DynamicUniformOffsets &) override;
        void SetViewport(const graphics::Viewport &viewport) override;
        void SetScissor(const graphics::Scissor &) override {}
        // Defined out of line with the other methods that touch FakeBackend,
        // which is still incomplete here.
        void DrawIndexed(uint32_t = 0, uint32_t = 1, uint32_t = 0, int32_t = 0,
                         uint32_t = 0) override;

    private:
        void RecordStage(graphics::ResourcePipelineStage stage);
        FakeBackend &backend_;
        graphics::CommandRecorderProfileCounters counters_;
    };

    class FakeBackend final : public graphics::RenderBackend
    {
    public:
        explicit FakeBackend(std::shared_ptr<BackendProbe> probe, bool primitive_id = false)
            : probe_(std::move(probe)), readback_(*probe_), recorder_(*this)
        {
            capabilities_.max_readonly_storage_buffer_bytes = 8 * 1024 * 1024;
            capabilities_.fragment_primitive_id = primitive_id;
            capabilities_.compute = probe_->compute_supported;
            capabilities_.indexed_multi_draw_indirect = probe_->compute_supported;
            capabilities_.indirect_first_instance = probe_->compute_supported;
            capabilities_.max_draw_indirect_count = probe_->compute_supported ? 2 : 0;
            capabilities_.max_compute_group_count = {65535, 65535, 65535};
        }

        uint64_t GetLastSubmittedSerial() const noexcept override {return probe_->submitted_serial;}
        ~FakeBackend() override { probe_->events.push_back("backend_destruct"); }

        void Initialize(WindowHandle) override
        {
            probe_->events.push_back("backend_initialize");
            if (probe_->fail_initialize)
            {
                throw std::runtime_error("fake backend initialization failure");
            }
        }

        graphics::PipelineHandle CreatePipelineResource(const graphics::PipelineDesc &desc) override
        {
            ++probe_->pipeline_create_count;
            if (probe_->fail_pipeline_creation)
                return {};
            probe_->pipelines.push_back(
                {desc.color_attachment_formats, desc.descriptor_binding_descs});
            return MakeHandle<graphics::PipelineHandle>();
        }

        bool DestroyPipelineResource(graphics::PipelineHandle) override
        {
            ++probe_->pipeline_destroy_count;
            probe_->events.push_back("destroy_pipeline");
            return true;
        }

        graphics::MeshHandle CreateMesh(const data::MeshData &) override
        {
            ++probe_->mesh_create_count;
            if (probe_->fail_mesh_creation)
            {
                return {};
            }
            return MakeHandle<graphics::MeshHandle>();
        }

        bool DestroyMesh(graphics::MeshHandle) override
        {
            ++probe_->mesh_destroy_count;
            probe_->events.push_back("destroy_mesh");
            return true;
        }

        graphics::TextureHandle CreateTexture(const data::TextureData &,
                                              const graphics::TextureSettings &) override
        {
            ++probe_->texture_create_count;
            if (probe_->fail_texture_creation)
            {
                return {};
            }
            return MakeHandle<graphics::TextureHandle>();
        }

        bool DestroyTexture(graphics::TextureHandle) override { return true; }

        graphics::SamplerHandle CreateSampler(const graphics::SamplerSettings &) override
        {
            ++probe_->sampler_create_count;
            if (probe_->fail_sampler_creation ||
                (probe_->fail_sampler_creation_after >= 0 &&
                 probe_->sampler_create_count > probe_->fail_sampler_creation_after))
            {
                return {};
            }
            return MakeHandle<graphics::SamplerHandle>();
        }

        bool DestroySampler(graphics::SamplerHandle) override
        {
            ++probe_->sampler_destroy_count;
            probe_->events.push_back("destroy_sampler");
            return true;
        }

        graphics::RenderTargetHandle CreateRenderTarget(
            const graphics::RenderTargetDesc &desc) override
        {
            if (probe_->fail_render_target ||
                (probe_->fail_render_target_after >= 0 &&
                 static_cast<int>(probe_->targets.size()) >= probe_->fail_render_target_after))
            {
                return {};
            }

            // Must match RenderTargetName's order and size, which is what the
            // renderer creates in one initialization.
            static constexpr const char *names[] = {
                "SceneColor", "GBuffer",    "DirectionalShadow",
                "SpotShadow", "PointShadow", "CaptureOutput", "DebugViewOutput",
            };
            constexpr std::size_t name_count = sizeof(names) / sizeof(names[0]);
            const std::size_t name_index = probe_->targets.size() % name_count;
            const char *name = desc.color_attachments.size() == 3
                                   ? "TemporalHistory"
                                   : names[name_index];
            probe_->targets.push_back({name, desc.width, desc.height});
            const graphics::RenderTargetHandle handle = MakeHandle<graphics::RenderTargetHandle>();
            target_names_[handle.id] = name;
            target_extents_[handle.id] = {desc.width, desc.height};
            return handle;
        }

        graphics::RenderTargetHandle AcquireTransientRenderTarget(
            const graphics::RenderTargetDesc &desc) override
        {
            // The fake backend models no GPU storage, so a transient target is
            // simply a fresh handle. The events let a test see that a caller
            // took the pooled path rather than a named target.
            probe_->events.push_back("transient_acquire");
            const int acquisition = probe_->transient_acquire_count++;
            if (probe_->fail_transient_acquire_after >= 0 &&
                acquisition >= probe_->fail_transient_acquire_after)
            {
                return {};
            }
            const auto handle = MakeHandle<graphics::RenderTargetHandle>();
            target_extents_[handle.id] = {desc.width, desc.height};
            return handle;
        }

        void FinalizeProfileConfigurationForTest() noexcept
        {
            FinalizeGpuProfilePassConfiguration();
        }

        void ReleaseTransientRenderTarget(graphics::RenderTargetHandle) override
        {
            ++probe_->transient_release_count;
            probe_->events.push_back("transient_release");
        }

        void DiscardTransientRenderTargets() override
        {
            probe_->events.push_back("transient_discard");
        }

        bool DestroyRenderTarget(graphics::RenderTargetHandle) override
        {
            ++probe_->render_target_destroy_count;
            probe_->events.push_back("destroy_target");
            return true;
        }

        graphics::TextureHandle GetRenderTargetColor(graphics::RenderTargetHandle target) override
        {
            return {target.id, 0};
        }

        graphics::TextureHandle GetRenderTargetColorAttachment(
            graphics::RenderTargetHandle target, uint32_t index) override
        {
            return {target.id + index * 100000u, 0};
        }

        graphics::TextureHandle GetRenderTargetDepthAttachment(
            graphics::RenderTargetHandle target) override
        {
            return {target.id, 0};
        }

        graphics::TextureHandle GetRenderTargetSampledDepthAttachment(
            graphics::RenderTargetHandle target) override
        {
            return {target.id + 3200000u, 0};
        }

        graphics::RenderTargetView GetRenderTargetView(
            graphics::RenderTargetHandle target) override
        {
            const auto extent = target_extents_.at(target.id);
            return {extent.first, extent.second, static_cast<uintptr_t>(target.id),
                    static_cast<uintptr_t>(target.id)};
        }

        graphics::IRenderTargetReadback *GetRenderTargetReadback() override
        {
            return &readback_;
        }

        graphics::DescriptorSetHandle CreateResourceBindingSet(
            graphics::PipelineHandle, const graphics::ResourceBindingSetDesc &desc) override
        {
            ++probe_->descriptor_set_create_count;
            probe_->resource_binding_snapshots.push_back(desc);
            std::array<uint32_t, 4> environment_texture_ids{
                KPENGINE_NULL_HANDLE, KPENGINE_NULL_HANDLE,
                KPENGINE_NULL_HANDLE, KPENGINE_NULL_HANDLE};
            for (const graphics::ResourceBinding &binding : desc.bindings)
            {
                const auto *const sampled = std::get_if<graphics::SampledTextureBinding>(&binding);
                if (sampled == nullptr || sampled->binding < 7 || sampled->binding > 10)
                {
                    continue;
                }
                environment_texture_ids[sampled->binding - 7] = sampled->texture.id;
            }
            if (std::all_of(environment_texture_ids.begin(), environment_texture_ids.end(),
                            [](uint32_t id) { return id != KPENGINE_NULL_HANDLE; }))
            {
                probe_->environment_binding_snapshots.push_back(environment_texture_ids);
            }
            const auto handle = MakeHandle<graphics::DescriptorSetHandle>();
            probe_->binding_descriptions[handle] = desc;
            return handle;
        }

        bool DestroyResourceBindingSet(graphics::DescriptorSetHandle) override { return true; }

        void BindResourceBindingSet(graphics::PipelineHandle,
                                    graphics::DescriptorSetHandle) override
        {
        }

        void BeginFrame() override { probe_->events.push_back("begin_frame"); }

        graphics::CommandRecorder *GetCommandRecorder() override
        {
            return probe_->missing_command_recorder ? nullptr : &recorder_;
        }

        graphics::RayTracingResourceOwner *GetRayTracingResourceOwner() override { return probe_->ray_tracing_owner; }

        void EndFrame() override
        {
            probe_->events.push_back("end_frame");
            if (probe_->fail_submission)
                throw std::runtime_error("Injected submission failure");
        }
        uint64_t GetCompletedSubmissionSerial() const noexcept override { return probe_->completed_submission_serial; }

        GraphicsAPIType GetGraphicsAPI() const override
        {
            return probe_->graphics_api;
        }

        graphics::IEditorPresentationBridge *GetEditorPresentationBridge() override
        {
            return nullptr;
        }

        graphics::BufferHandle CreateUniformBuffer(uint32_t) override
        {
            const graphics::BufferHandle handle = MakeHandle<graphics::BufferHandle>();
            uniform_buffers_[handle.id] = {};
            return handle;
        }

        void *MapUniformBuffer(graphics::BufferHandle handle, size_t size) override
        {
            if (probe_->fail_uniform_mapping)
            {
                return nullptr;
            }
            auto &storage = uniform_buffers_[handle.id];
            storage.resize(size);
            return storage.data();
        }

        graphics::BufferHandle CreateBuffer(const graphics::BufferDesc &desc,
                                            std::span<const std::byte> initial_data) override
        {
            if (desc.role == graphics::BufferRole::Storage)
            {
                if (desc.capacity_bytes > probe_->fail_storage_above_bytes)
                {
                    if (probe_->throw_storage_create) throw std::runtime_error("storage allocation failure");
                    return {};
                }
                ++probe_->storage_create_count;
            }
            const auto handle=MakeHandle<graphics::BufferHandle>();
            probe_->storage_payloads[handle]={initial_data.begin(),initial_data.end()};
            return handle;
        }

        bool WriteFrameBuffer(graphics::BufferHandle buffer, size_t offset,
                              std::span<const std::byte> bytes) override
        {
            if (probe_->fail_storage_write) return false;
            auto &payload = probe_->storage_payloads[buffer];
            payload.resize(offset + bytes.size());
            std::memcpy(payload.data() + offset, bytes.data(), bytes.size());
            return true;
        }

        uint32_t GetCurrentFrameIndex() const override { return 0; }
        GpuStats GetGpuStats() const override { return probe_->gpu_stats; }
        uint32_t GetFramesInFlight() const override { return 1; }
        size_t GetUniformBufferAlignment() const override { return 16; }
        graphics::Extent2D GetRenderExtent() const override { return probe_->render_extent; }

        void WaitIdle() override
        {
            ++probe_->wait_idle_count;
            probe_->events.push_back("wait_idle");
        }

        void Cleanup() override
        {
            ++probe_->cleanup_count;
            probe_->events.push_back("backend_cleanup");
        }

        graphics::BufferHandle CreateVertexBuffer(std::span<const std::byte>) override
        {
            return MakeHandle<graphics::BufferHandle>();
        }

        graphics::BufferHandle CreateIndexBuffer(std::span<const std::byte>) override
        {
            return MakeHandle<graphics::BufferHandle>();
        }

        bool DestroyBufferResource(graphics::BufferHandle) override { ++probe_->buffer_destroy_count; return true; }

        bool RecordBeginTarget(graphics::RenderTargetHandle target)
        {
            ++probe_->render_target_begin_count;
            const auto it = target_names_.find(target.id);
            probe_->events.push_back(it == target_names_.end() ? "unknown_target"
                                                               : "target:" + it->second);
            return !probe_->fail_begin_render_target;
        }

        void RecordEndTarget()
        {
            ++probe_->render_target_end_count;
            probe_->events.push_back("end_target");
        }

        BackendProbe &Probe() noexcept { return *probe_; }
        void RecordRenderTargetUsage(graphics::RenderTargetHandle target,
                                     graphics::ResourceUsage usage,
                                     graphics::RenderTargetAttachmentScope scope)
        {
            probe_->target_usage_requirements.push_back({target, usage, scope});
        }
        void RecordBufferUsage(graphics::BufferHandle buffer, graphics::ResourceUsage usage)
        {
            probe_->buffer_usage_requirements.emplace_back(buffer, usage);
        }
        void RecordAccelerationStructureUsage(
            graphics::AccelerationStructureHandle handle, graphics::ResourceUsage usage)
        {
            probe_->acceleration_structure_usage_requirements.emplace_back(handle, usage);
        }

        void RecordViewport(const graphics::Viewport &viewport)
        {
            probe_->viewports.push_back(viewport);
        }

        void RecordDraw() { ++probe_->draw_count; }

    private:
        template <typename HandleT>
        HandleT MakeHandle()
        {
            return {next_handle_++, 0};
        }

        std::shared_ptr<BackendProbe> probe_;
        FakeReadback readback_;
        FakeCommandRecorder recorder_;
        uint32_t next_handle_ = 1;
        std::unordered_map<uint32_t, std::string> target_names_;
        std::unordered_map<uint32_t, std::pair<uint32_t, uint32_t>> target_extents_;
        std::unordered_map<uint32_t, std::vector<uint8_t>> uniform_buffers_;
    };

    inline bool FakeCommandRecorder::BeginRenderTarget(graphics::RenderTargetHandle target)
    {
        backend_.Probe().begun_targets.push_back(target);
        return backend_.RecordBeginTarget(target);
    }

    inline bool FakeCommandRecorder::BeginRenderTargetWithColorLoad(
        graphics::RenderTargetHandle target, graphics::RenderTargetLoadOp load)
    {
        backend_.Probe().color_load_overrides.emplace_back(target, load);
        return BeginRenderTarget(target);
    }

    inline void FakeCommandRecorder::EndRenderTarget() { backend_.RecordEndTarget(); }

    inline bool FakeCommandRecorder::RequireRenderTargetUsage(
        graphics::RenderTargetHandle target, graphics::ResourceUsage usage,
        graphics::RenderTargetAttachmentScope scope)
    {
        backend_.RecordRenderTargetUsage(target, usage, scope);
        return !backend_.Probe().fail_render_target_usage;
    }

    inline bool FakeCommandRecorder::BindPipeline(graphics::PipelineHandle)
    {
        return !backend_.Probe().fail_pipeline_binding;
    }

    inline bool FakeCommandRecorder::BindComputePipeline(graphics::PipelineHandle)
    { return backend_.Probe().compute_supported && !backend_.Probe().fail_pipeline_binding; }
    inline bool FakeCommandRecorder::DispatchCompute(const graphics::DispatchArguments &groups)
    {
        if (!backend_.GetCapabilities().ValidDispatch(groups)) return false;
        if (groups.x && groups.y && groups.z) ++backend_.Probe().compute_dispatch_count;
        return true;
    }
    inline bool FakeCommandRecorder::DispatchComputeIndirect(graphics::BufferHandle, size_t)
    { if (!backend_.Probe().compute_supported) return false; ++backend_.Probe().indirect_dispatch_count; return true; }
    inline bool FakeCommandRecorder::DrawIndexedIndirect(graphics::BufferHandle, size_t, uint32_t count, uint32_t)
    { if (!backend_.Probe().compute_supported) return false; if (count) ++backend_.Probe().indirect_draw_count; return true; }

    inline bool FakeCommandRecorder::BindResourceBindings(
        graphics::PipelineHandle, graphics::DescriptorSetHandle set,
        const graphics::DynamicUniformOffsets &offsets)
    {
        backend_.Probe().last_bound_set = set;
        backend_.Probe().last_dynamic_offsets = offsets;
        return !backend_.Probe().fail_resource_binding;
    }

    inline const graphics::ResourceBindingSetDesc *FakeCommandRecorder::GetResourceBindings(
        graphics::DescriptorSetHandle handle) const
    {
        const auto &descriptions = backend_.Probe().binding_descriptions;
        const auto found = descriptions.find(handle);
        return found == descriptions.end() ? nullptr : &found->second;
    }

    inline void FakeCommandRecorder::RecordStage(graphics::ResourcePipelineStage stage)
    {
        backend_.Probe().requirement_stages.push_back(stage);
    }

    inline const graphics::RayTracingResourceBindingSetDesc *FakeCommandRecorder::GetRayTracingBindings(
        graphics::DescriptorSetHandle handle) const
    {
        const auto &descriptions = backend_.Probe().ray_binding_descriptions;
        const auto found = descriptions.find(handle);
        return found == descriptions.end() ? nullptr : &found->second;
    }

    inline bool FakeCommandRecorder::RequireBufferUsage(
        graphics::BufferHandle buffer, graphics::ResourceUsage usage)
    {
        backend_.RecordBufferUsage(buffer, usage);
        return buffer.IsValid() && !backend_.Probe().fail_buffer_usage;
    }

    inline bool FakeCommandRecorder::RequireAccelerationStructureUsage(
        graphics::AccelerationStructureHandle handle, graphics::ResourceUsage usage)
    {
        backend_.RecordAccelerationStructureUsage(handle, usage);
        return handle.IsValid() && !backend_.Probe().fail_acceleration_structure_usage;
    }

    inline void FakeCommandRecorder::SetViewport(const graphics::Viewport &viewport)
    {
        backend_.RecordViewport(viewport);
    }

    inline void FakeCommandRecorder::DrawIndexed(uint32_t count, uint32_t instances, uint32_t, int32_t,
                                                 uint32_t)
    {
        backend_.RecordDraw();
        ++counters_.draw_calls_emitted;
        counters_.instances_emitted += instances;
        counters_.indices_emitted += uint64_t(count) * instances;
    }
}

#endif // KPENGINE_TEST_SUPPORT_FAKE_RENDER_BACKEND_H
