#pragma once

#include "common/render_backend.h"
#include <GLES3/gl3.h>
#include <emscripten/html5.h>
#include <unordered_map>

namespace kpengine::graphics
{
    class WebGL2Backend final : public RenderBackend, public CommandRecorder
    {
    public:
        ~WebGL2Backend() override { Cleanup(); }
        void Initialize(WindowHandle) override;
        void Cleanup() override;
        GraphicsAPIType GetGraphicsAPI() const override { return GraphicsAPIType::GRAPHICS_API_WEBGL2; }
        IEditorPresentationBridge *GetEditorPresentationBridge() override { return nullptr; }
        CommandRecorder *GetCommandRecorder() override { return ready_ ? this : nullptr; }
        bool IsFrameReady() override;
        void BeginFrame() override;
        void EndFrame() override;
        void WaitIdle() override;
        uint32_t GetCurrentFrameIndex() const override { return 0; }
        uint32_t GetFramesInFlight() const override { return 1; }
        size_t GetUniformBufferAlignment() const override { return alignment_; }
        Extent2D GetRenderExtent() const override { return {uint32_t(width_), uint32_t(height_)}; }
        uint64_t GetLastSubmittedSerial() const noexcept override { return submitted_; }
        uint64_t GetCompletedSubmissionSerial() const noexcept override { return completed_; }
        uint64_t GetDeviceGeneration() const noexcept override { return generation_; }
        std::optional<std::string> GetValidationDiagnostic() const override { return error_; }
        bool HasRecordingFailure() const noexcept override { return error_.has_value(); }

        BufferHandle CreateVertexBuffer(std::span<const std::byte>) override;
        BufferHandle CreateIndexBuffer(std::span<const std::byte>) override;
        BufferHandle CreateBuffer(const BufferDesc &, std::span<const std::byte>) override;
        bool WriteFrameBuffer(BufferHandle, size_t, std::span<const std::byte>) override;
        BufferHandle CreateUniformBuffer(uint32_t) override;
        void *MapUniformBuffer(BufferHandle, size_t) override;
        void MarkUniformBufferRangeWritten(BufferHandle, size_t, size_t) override;
        bool DestroyBufferResource(BufferHandle) override;
        MeshHandle CreateMesh(const MeshData &) override;
        bool DestroyMesh(MeshHandle) override;
        TextureHandle CreateTexture(const TextureData &, const TextureSettings &) override;
        bool DestroyTexture(TextureHandle) override;
        SamplerHandle CreateSampler(const SamplerSettings &) override;
        bool DestroySampler(SamplerHandle) override;
        RenderTargetHandle CreateRenderTarget(const RenderTargetDesc &) override;
        bool DestroyRenderTarget(RenderTargetHandle) override;
        RenderTargetHandle AcquireTransientRenderTarget(const RenderTargetDesc &d) override { return CreateRenderTarget(d); }
        void ReleaseTransientRenderTarget(RenderTargetHandle h) override { DestroyRenderTarget(h); }
        void DiscardTransientRenderTargets() override {}
        TextureHandle GetRenderTargetColor(RenderTargetHandle h) override { return GetRenderTargetColorAttachment(h, 0); }
        TextureHandle GetRenderTargetColorAttachment(RenderTargetHandle, uint32_t) override;
        TextureHandle GetRenderTargetDepthAttachment(RenderTargetHandle) override;
        TextureHandle GetRenderTargetSampledDepthAttachment(RenderTargetHandle) override { return {}; }
        RenderTargetView GetRenderTargetView(RenderTargetHandle) override;
        PipelineHandle CreatePipelineResource(const PipelineDesc &) override;
        bool DestroyPipelineResource(PipelineHandle) override;
        DescriptorSetHandle CreateResourceBindingSet(PipelineHandle, const ResourceBindingSetDesc &) override;
        bool DestroyResourceBindingSet(DescriptorSetHandle) override;
        void BindResourceBindingSet(PipelineHandle p, DescriptorSetHandle h) override { BindResourceBindings(p, h, {}); }

        bool BeginRenderTarget(RenderTargetHandle) override;
        bool BeginPresentation(const std::array<float, 4> *) override;
        void EndRenderTarget() override;
        bool RequireRenderTargetUsage(RenderTargetHandle, ResourceUsage, RenderTargetAttachmentScope) override;
        bool RequireBufferUsage(BufferHandle, ResourceUsage) override;
        bool BindPipeline(PipelineHandle) override;
        void BindMesh(MeshHandle) override;
        bool BindGeometry(const GeometryView &) override;
        bool BindResourceBindings(PipelineHandle, DescriptorSetHandle, const DynamicUniformOffsets &) override;
        void SetViewport(const Viewport &) override;
        void SetScissor(const Scissor &) override;
        void DrawIndexed(uint32_t, uint32_t, uint32_t, int32_t, uint32_t) override;

    private:
        // Keep slot generations across context restoration.
        template<class H, class T>
        struct Pool
        {
            HandleSystem<H> ids;
            std::unordered_map<H, T> live;
            H Add(T value)
            {
                auto h = ids.Create();
                live.emplace(h, std::move(value));
                return h;
            }
            T *Get(H h)
            {
                auto it = live.find(h);
                return it == live.end() ? nullptr : &it->second;
            }
            bool Drop(H h) { return live.erase(h) && ids.Destroy(h); }
            void Clear()
            {
                for (auto &[h, value] : live) ids.Destroy(h);
                live.clear();
            }
        };

        struct Buffer
        {
            GLuint name{};
            BufferDesc desc{};
            std::vector<std::byte> staging;
            size_t first = SIZE_MAX, end = 0;
        };
        struct Geometry { GeometryView view; uint32_t first, count; };
        struct Image { GLuint name; bool attachment, depth; };
        struct Target { GLuint fbo; RenderTargetDesc desc; TextureHandle color, depth; };
        struct Slot { DescriptorType type; GLuint unit; size_t bytes; };
        struct Program
        {
            GLuint name;
            PipelineDesc desc;
            std::vector<std::unordered_map<uint32_t, Slot>> slots;
            Geometry geometry{};
            GLuint vao{};
        };
        struct Set { PipelineHandle pipeline; ResourceBindingSetDesc desc; };
        Pool<BufferHandle, Buffer> buffers_;
        Pool<MeshHandle, Geometry> meshes_;
        Pool<TextureHandle, Image> images_;
        Pool<SamplerHandle, GLuint> samplers_;
        Pool<RenderTargetHandle, Target> targets_;
        Pool<PipelineHandle, Program> programs_;
        Pool<DescriptorSetHandle, Set> sets_;

        bool Fail(std::string message);
        void Restore();
        void ResetObjects(bool lost);
        void Complete();
        enum class Kind { Buffer, Texture, Target, Sampler, Program, Vao };
        void Retire(Kind kind, GLuint name);
        bool BeginPass(RenderTargetHandle, const RenderTargetDesc &);
        bool ConfigureBindings(Program &);
        bool CheckBindings(const Set &, const DynamicUniformOffsets &, bool apply);
        bool BoundResourcesLive();
        TextureHandle MakeImage(uint32_t, uint32_t, bool, const void *);
        void InvalidateGeometry();

        std::string canvas_;
        EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context_{};
        bool ready_ = false, recording_ = false, pass_ = false;
        std::optional<std::string> error_;
        GLint alignment_{}, max_texture_{}, max_attributes_{}, max_blocks_{}, max_units_{};
        uint64_t generation_{}, submitted_{}, completed_{};
        GLsync fence_{};
        std::vector<std::pair<Kind, GLuint>> retired_;
        RenderTargetDesc active_desc_;
        RenderTargetHandle target_;
        PipelineHandle pipeline_;
        std::vector<DescriptorSetHandle> bound_;
        bool geometry_bound_ = false;
    };
}
