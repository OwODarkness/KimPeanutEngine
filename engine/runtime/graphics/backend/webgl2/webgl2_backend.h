#pragma once

#include "common/render_backend.h"
#include <GLES3/gl3.h>
#include <emscripten/html5.h>
#include <array>
#include <deque>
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
        uint32_t GetCurrentFrameIndex() const override { return submitted_ % frames_in_flight; }
        uint32_t GetFramesInFlight() const override { return frames_in_flight; }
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
        TextureHandle GetRenderTargetSampledDepthAttachment(RenderTargetHandle) override;
        RenderTargetView GetRenderTargetView(RenderTargetHandle) override;
        PipelineHandle CreatePipelineResource(const PipelineDesc &) override;
        bool DestroyPipelineResource(PipelineHandle) override;
        DescriptorSetHandle CreateResourceBindingSet(PipelineHandle, const ResourceBindingSetDesc &) override;
        bool DestroyResourceBindingSet(DescriptorSetHandle) override;
        void BindResourceBindingSet(PipelineHandle p, DescriptorSetHandle h) override { BindResourceBindings(p, h, {}); }

        bool BeginRenderTarget(RenderTargetHandle) override;
        bool BeginRenderTargetWithColorLoad(RenderTargetHandle, RenderTargetLoadOp) override;
        bool BeginPresentation(const std::array<float, 4> *) override;
        void EndRenderTarget() override;
        bool RequireRenderTargetUsage(RenderTargetHandle, ResourceUsage, RenderTargetAttachmentScope) override;
        bool RequireBufferUsage(BufferHandle, ResourceUsage) override;
        bool BindPipeline(PipelineHandle) override;
        void BindMesh(MeshHandle) override;
        bool BindGeometry(const GeometryView &) override;
        const ResourceBindingSetDesc *GetResourceBindings(DescriptorSetHandle handle) const override
        {
            const auto it = sets_.live.find(handle);
            return it == sets_.live.end() ? nullptr : &it->second.desc;
        }
        const std::vector<std::vector<DescriptorBindingDesc>> *GetPipelineBindings(PipelineHandle handle) const override
        {
            const auto it = programs_.live.find(handle);
            return it == programs_.live.end() ? nullptr : &it->second.desc.descriptor_binding_descs;
        }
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
            GLuint storage_texture{};
            uint32_t storage_width{};
            BufferDesc desc{};
            std::vector<std::byte> staging;
            size_t first = SIZE_MAX, end = 0;
        };
        struct Geometry { GeometryView view; uint32_t first, count; };
        struct Image { GLuint name; bool attachment, sampleable, depth; };
        struct SamplerNames { GLuint regular, depth; };
        static constexpr uint32_t max_colors = 8;
        struct Target
        {
            GLuint fbo{};
            RenderTargetDesc desc;
            std::vector<TextureHandle> colors;
            TextureHandle depth;
        };
        struct Slot { DescriptorType type; GLuint unit; size_t bytes; GLint storage_range = -1; };
        struct VertexArray { GLuint name{}; GeometryView view; };
        struct Program
        {
            GLuint name;
            PipelineDesc desc;
            std::vector<std::unordered_map<uint32_t, Slot>> slots;
            std::unordered_map<BufferHandle, VertexArray> vertex_arrays;
        };
        struct Set { PipelineHandle pipeline; ResourceBindingSetDesc desc; };
        Pool<BufferHandle, Buffer> buffers_;
        Pool<MeshHandle, Geometry> meshes_;
        Pool<TextureHandle, Image> images_;
        Pool<SamplerHandle, SamplerNames> samplers_;
        Pool<RenderTargetHandle, Target> targets_;
        Pool<PipelineHandle, Program> programs_;
        Pool<DescriptorSetHandle, Set> sets_;

        bool Fail(std::string message);
        void Restore();
        void ResetObjects(bool lost);
        void CompleteSubmission();
        enum class Kind { Buffer, Texture, Target, Sampler, Program, Vao };
        struct RetiredObject { Kind kind; GLuint name; uint64_t serial; };
        void Retire(Kind kind, GLuint name);
        static void DeleteObject(Kind kind, GLuint name);
        void RetireSampler(const SamplerNames &names);
        bool BeginPass(RenderTargetHandle, const RenderTargetDesc &, std::optional<RenderTargetLoadOp> color_load = {});
        bool ConfigureBindings(Program &);
        void BindTextureUnit(GLuint unit, GLuint texture, GLuint sampler, bool upload = false);
        bool CheckBindings(const Set &, const DynamicUniformOffsets &, bool apply);
        bool BoundResourcesLive();
        BufferHandle CreateReadOnlyStorage(const BufferDesc &, std::span<const std::byte>);
        void FlushReadOnlyStorage(Buffer &buffer);
        void ConfigureTextureFormats(bool color_buffer_float);
        bool SupportsColorAttachment(TextureFormat) const noexcept;
        bool SupportsDepthAttachment(TextureFormat) const noexcept;
        TextureHandle MakeImage(uint32_t width, uint32_t height, GLenum internal_format,
                                uint32_t levels, bool attachment, bool sampleable);
        void RetireVertexArrays(Program &, BufferHandle = {});

        std::string canvas_;
        EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context_{};
        bool ready_ = false, recording_ = false, pass_ = false;
        std::optional<std::string> error_;
        GLint alignment_{}, max_texture_{}, max_attributes_{}, max_blocks_{}, max_units_{};
        uint64_t generation_{}, submitted_{}, completed_{};
        static constexpr uint32_t frames_in_flight = 2;
        std::array<GLsync, frames_in_flight> fences_{};
        std::deque<RetiredObject> retired_;
        std::deque<std::pair<uint64_t, DescriptorSetHandle>> transient_sets_;
        RenderTargetDesc active_desc_;
        RenderTargetHandle target_;
        PipelineHandle pipeline_;
        std::vector<DescriptorSetHandle> bound_;
        struct TextureUnit { GLuint texture{}, sampler{}; };
        std::vector<TextureUnit> texture_units_;
        GLuint vertex_array_{};
        IndexBufferView index_view_;
        uint32_t first_index_{}, index_count_{};
    };
}
