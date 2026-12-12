#ifndef KPENGINE_RUNTIME_GRAPHICS_OPENGL_BACKEND_H
#define KPENGINE_RUNTIME_GRAPHICS_OPENGL_BACKEND_H

#include <array>
#include <deque>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>
#include <glad/glad.h>

#include "common/render_backend.h"
#include "opengl_command_recorder.h"
#include "opengl_context.h"
#include "opengl_editor_bridge.h"

namespace kpengine::graphics
{
    struct OpenglRenderTargetReadbackSource;

    class OpenglBackend : public RenderBackend
    {
    public:
        OpenglBackend();
        ~OpenglBackend();
    public:
        virtual void Initialize(WindowHandle native_window) override;
        IRenderTargetReadback *GetRenderTargetReadback() override;
        PipelineHandle CreatePipelineResource(const PipelineDesc &pipeline_desc) override;
        bool DestroyPipelineResource(PipelineHandle handle) override;
        MeshHandle CreateMesh(const data::MeshData &data) override;
        bool DestroyMesh(MeshHandle handle) override;
        TextureHandle CreateTexture(const data::TextureData &data,
                                    const TextureSettings &settings) override;
        bool DestroyTexture(TextureHandle handle) override;
        SamplerHandle CreateSampler(const SamplerSettings &settings) override;
        bool DestroySampler(SamplerHandle handle) override;
        RenderTargetHandle CreateRenderTarget(const RenderTargetDesc &desc) override;
        bool DestroyRenderTarget(RenderTargetHandle handle) override;
        RenderTargetHandle AcquireTransientRenderTarget(const RenderTargetDesc &desc) override;
        void ReleaseTransientRenderTarget(RenderTargetHandle handle) override;
        void DiscardTransientRenderTargets() override;
        TextureHandle GetRenderTargetColor(RenderTargetHandle handle) override;
        TextureHandle GetRenderTargetColorAttachment(RenderTargetHandle handle,
                                                     uint32_t index) override;
        TextureHandle GetRenderTargetDepthAttachment(RenderTargetHandle handle) override;
        TextureHandle GetRenderTargetSampledDepthAttachment(RenderTargetHandle handle) override;
        RenderTargetView GetRenderTargetView(RenderTargetHandle handle) override;
        DescriptorSetHandle CreateResourceBindingSet(
            PipelineHandle pipeline, const ResourceBindingSetDesc &desc) override;
        bool DestroyResourceBindingSet(DescriptorSetHandle handle) override;
        BindlessTextureHandle AcquireBindlessTexture(TextureHandle texture,
                                                     SamplerHandle sampler) override;
        bool ReleaseBindlessTexture(BindlessTextureHandle handle) override;
        void BindResourceBindingSet(PipelineHandle pipeline,
                                    DescriptorSetHandle handle) override;
        virtual void BeginFrame() override;
        GpuProfilePreparation PrepareGpuProfileFrame(uint64_t, uint64_t, std::span<const uint32_t>) override;
        uint64_t GetLastSubmittedSerial() const noexcept override { return profile_submission_serial_; }
        uint64_t GetCompletedSubmissionSerial() const noexcept override { return completed_submission_serial_; }
        void BeginGpuProfilePass(uint32_t pass_id) override;
        void EndGpuProfilePass(uint32_t pass_id) override;
        std::vector<GpuProfileTiming> ConsumeCompletedGpuProfileTimings() override;
        const char *GetPresentModeName() const override { return "vsync"; }
        BackendProfileCounters GetBackendProfileCounters() const override
        {
            return profile_counters_;
        }
        CommandRecorder *GetCommandRecorder() override;
        virtual void EndFrame() override;
        GraphicsAPIType GetGraphicsAPI() const override
        {
            return GraphicsAPIType::GRAPHICS_API_OPENGL;
        }
        IEditorPresentationBridge *GetEditorPresentationBridge() override
        {
            return &editor_presentation_bridge_;
        }
        BufferHandle CreateUniformBuffer(uint32_t size) override;
        void *MapUniformBuffer(BufferHandle handle, size_t size) override;
        BufferHandle CreateBuffer(const BufferDesc &desc,
                                  std::span<const std::byte> initial_data) override;
        bool WriteFrameBuffer(BufferHandle buffer, size_t offset,
                              std::span<const std::byte> data) override;
        void MarkUniformBufferRangeWritten(BufferHandle handle, size_t offset,
                                            size_t size) override;
        uint32_t GetCurrentFrameIndex() const override { return 0; }
        uint32_t GetFramesInFlight() const override { return 1; }
        size_t GetUniformBufferAlignment() const override;
        Extent2D GetRenderExtent() const override;
        TextureFormat GetPresentationColorFormat() const override;
        void WaitIdle() override;
        virtual void Cleanup() override;
    public:
        BufferHandle CreateVertexBuffer(std::span<const std::byte> data) override;
        BufferHandle CreateIndexBuffer(std::span<const std::byte> data) override;
        bool DestroyBufferResource(BufferHandle handle) override;

    private:
        void InitializeCapabilities();
        GraphicsContext CreateGraphicsContext();
        void CollectCompletedGpuProfileTimings();
        void UploadDirtyUniformBuffers();
        std::optional<BufferDesc> GetGeometryBufferDesc(BufferHandle handle) const;
        GLuint GetGeometryBuffer(BufferHandle handle) const;
        void ResetCurrentFrameGeometryBuffers() noexcept;
        void DestroyGeometryBuffers();
        OpenglRenderTargetReadbackSource GetRenderTargetReadbackSource(
            const RenderTargetReadbackRequest &request) const;
    private:
        std::unique_ptr<class MeshManager> mesh_manager_;
        std::deque<std::pair<uint64_t, GLsync>> submission_fences_;
        uint64_t completed_submission_serial_ = 0;
        std::unique_ptr<class TextureManager> texture_manager_;
        std::unique_ptr<class SamplerManager> sampler_manager_;
        std::unique_ptr<class OpenglPipelineManager> pipeline_manager_;
        std::unique_ptr<class OpenglBindlessTextureTable> bindless_texture_table_;
        std::unique_ptr<class OpenglRenderTargetReadback> render_target_readback_;

        std::vector<RenderTargetResource> render_targets_;
        // Released transient targets, immediately reusable because OpenGL orders
        // commands implicitly and already reuses one target set across frames.
        struct TransientTargetEntry
        {
            RenderTargetHandle handle;
            RenderTargetDesc desc;
        };
        std::vector<TransientTargetEntry> transient_reusable_;
        std::vector<GLuint> render_target_framebuffers_;
        HandleSystem<RenderTargetHandle> render_target_handles_;


        OpenglContext context_;
        OpenglEditorBridge editor_presentation_bridge_;
        std::vector<std::unique_ptr<class OpenglDescriptorSet>> resource_binding_sets_;
        HandleSystem<DescriptorSetHandle> resource_binding_set_handles_;
        std::unordered_map<uint32_t, OpenglMappedUniformBuffer> mapped_uniform_buffers_;
        struct GeometryBufferResource
        {
            BufferDesc desc;
            GLuint native = 0;
            std::vector<bool> written_slots;
        };
        std::unordered_map<BufferHandle, std::unique_ptr<GeometryBufferResource>> geometry_buffers_;
        HandleSystem<BufferHandle> geometry_buffer_handles_;
        std::unique_ptr<OpenglCommandRecorder> command_recorder_;
        bool frame_active_ = false;
        std::vector<GLuint> profile_query_ids_;
        std::vector<GpuProfileTiming> completed_gpu_profile_timings_;
        std::array<GpuProfileFrame, 4> profile_frames_;
        size_t profile_active_slot_ = 4;
        uint64_t profile_submission_serial_ = 0;
        bool profile_gpu_timing_available_ = false;
        // A GL query keeps its last result, so a pass that was skipped this frame
        // would otherwise report the previous frame's value as if it were
        // current. The flags say which passes wrote a timestamp in the frame the
        // collection reads.
        std::vector<bool> profile_pass_queries_written_;

    };
}

#endif
