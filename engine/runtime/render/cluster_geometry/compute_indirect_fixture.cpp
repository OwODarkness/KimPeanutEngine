#include "compute_indirect_fixture.h"

#include <array>
#include <algorithm>
#include <mutex>
#include <optional>
#include <span>
#include <exception>
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "graphics/backend/common/render_backend.h"
#include "render/prepared_render_asset_catalog.h"
#include "render/render_resource_resolver.h"
#include "render/render_graph/render_graph_executor.h"

namespace kpengine::render
{
    using namespace graphics;
    namespace
    {
        constexpr uint32_t kExtent = 96;
        DescriptorBindingDesc Storage(uint32_t binding, StorageBindingAccess access,
                                      ShaderStage stage = ShaderStage::SHADER_STAGE_COMPUTE)
        { return {binding, 1, DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER, stage, access}; }

        std::shared_ptr<const asset::ShaderResource> Shader(const PreparedRenderAssetCatalog &assets,
                                                           BuiltInRenderAsset role, ShaderStage stage)
        {
            const auto program = assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(role));
            return program ? assets.Get<asset::ShaderResource>(program->GetData(stage, ShaderFormat::SHADER_FORMAT_GLSL)) : nullptr;
        }
    }

    struct ComputeIndirectFixture::Impl
    {
        mutable std::mutex mutex;
        ComputeIndirectFixtureStatus status;
        std::optional<std::string> request;
        std::array<BufferHandle, 5> buffers{};
        std::array<PipelineHandle, 4> compute{}; // Borrowed from the resolver cache.
        PipelineHandle raster;
        RenderTarget target;
        uint64_t retirement_serial = 0;
        bool readback_done = true;

        void Release(RenderBackend &backend)
        {
            target.Cleanup();
            if (raster.IsValid()) backend.DestroyPipelineResource(raster);
            raster = {};
            for (auto &buffer : buffers)
            { if (buffer.IsValid()) backend.DestroyBufferResource(buffer); buffer = {}; }
            status.live_resources = 0;
            retirement_serial = 0;
        }
    };

    ComputeIndirectFixture::ComputeIndirectFixture() : impl_(std::make_unique<Impl>()) {}
    ComputeIndirectFixture::~ComputeIndirectFixture() = default;

    bool ComputeIndirectFixture::Request(std::string mode)
    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->request || impl_->status.live_resources || impl_->status.state == "queued") return false;
        if (mode != "normal" && mode != "empty" && mode != "fail_binding" && mode != "fail_producer" &&
            mode != "skip_producer" && mode != "invalid_range") return false;
        impl_->request = mode;
        impl_->status.state = "queued";
        impl_->status.mode = std::move(mode);
        impl_->status.diagnostic.clear();
        ++impl_->status.attempt;
        return true;
    }

    ComputeIndirectFixtureStatus ComputeIndirectFixture::Status() const
    { std::lock_guard lock(impl_->mutex); return impl_->status; }

    void ComputeIndirectFixture::Cleanup(RenderBackend &backend)
    {
        std::lock_guard lock(impl_->mutex);
        impl_->Release(backend);
        impl_->request.reset();
    }

    void ComputeIndirectFixture::Tick(RenderBackend &backend, const PreparedRenderAssetCatalog &assets,
                                      RenderResourceResolver &resolver, uint64_t frame)
    {
        std::unique_lock lock(impl_->mutex);
        auto &state = *impl_;
        auto &status = state.status;
        status.supported = backend.GetCapabilities().SupportsComputeIndirect();
        if (state.retirement_serial && state.readback_done &&
            backend.GetCompletedSubmissionSerial() >= state.retirement_serial) state.Release(backend);
        if (!state.request) return;
        const auto mode = std::move(*state.request);
        state.request.reset();
        status.green_pixels = status.other_pixels = 0;
        if (!status.supported)
        { status.state = "unsupported"; status.diagnostic = "Conventional geometry retained; compute/indirect contract unavailable"; return; }
        status.state = "failed";
        status.diagnostic = "Fixture resource preparation failed";
        state.retirement_serial = backend.GetLastSubmittedSerial() + 1;
        state.readback_done = true;
        try
        {
        const auto create = [&](size_t index, const BufferDesc &desc, std::span<const std::byte> bytes = {}) {
            state.buffers[index] = backend.CreateBuffer(desc, bytes);
            if (state.buffers[index].IsValid()) ++status.live_resources;
            return state.buffers[index].IsValid();
        };
        constexpr std::array<float, 6> vertices{-0.75f, -0.75f, 0.75f, -0.75f, 0.f, 0.75f};
        constexpr std::array<uint32_t, 3> indices{1, 2, 3};
        constexpr auto storage = BufferUsage::StorageRead | BufferUsage::StorageWrite;
        if (!create(0, {BufferRole::Vertex, BufferUpdateMode::Immutable, sizeof(vertices)}, std::as_bytes(std::span(vertices))) ||
            !create(1, {BufferRole::Index, BufferUpdateMode::Immutable, sizeof(indices)}, std::as_bytes(std::span(indices))) ||
            !create(2, {BufferRole::Storage, BufferUpdateMode::GpuOnly, 80, storage | BufferUsage::Indirect}) ||
            !create(3, {BufferRole::Storage, BufferUpdateMode::GpuOnly, 16, storage | BufferUsage::Indirect}) ||
            !create(4, {BufferRole::Storage, BufferUpdateMode::GpuOnly, 16, storage})) return;

        constexpr auto write = StorageBindingAccess::WriteOnly, read = StorageBindingAccess::ReadOnly;
        const std::array roles{BuiltInRenderAsset::ComputeFixtureResetProgram, BuiltInRenderAsset::ComputeFixtureSetupProgram,
                              BuiltInRenderAsset::ComputeFixtureTraverseProgram, BuiltInRenderAsset::ComputeFixtureFinalizeProgram};
        const std::array<std::vector<DescriptorBindingDesc>, 4> layouts{{
            {Storage(0, write), Storage(1, write), Storage(2, write)}, {Storage(0, write)},
            {Storage(0, write)}, {Storage(0, write), Storage(1, read)}}};
        for (size_t i = 0; i < roles.size(); ++i)
        {
            const auto shader = Shader(assets, roles[i], ShaderStage::SHADER_STAGE_COMPUTE);
            if (!shader || shader->status != asset::ShaderStatus::Ready || !shader->data) return;
            state.compute[i] = resolver.GetOrCreateComputePipeline(assets.GetBuiltIn(roles[i]), {shader->data.get(), {layouts[i]}});
            if (!state.compute[i].IsValid()) return;
        }
        const auto vertex = Shader(assets, BuiltInRenderAsset::ComputeFixtureRasterProgram, ShaderStage::SHADER_STAGE_VERTEX);
        const auto fragment = Shader(assets, BuiltInRenderAsset::ComputeFixtureRasterProgram, ShaderStage::SHADER_STAGE_FRAGMENT);
        if (!vertex || !fragment || !vertex->data || !fragment->data) return;
        PipelineDesc raster{};
        raster.vert_shader = vertex->data.get(); raster.frag_shader = fragment->data.get();
        raster.binding_descs = {{0, 8, false}};
        raster.attri_descs = {{0, 0, VertexFormat::VERTEX_FORMAT_TWO_FLOATS, 0}};
        raster.raster_state.cull_mode = CullMode::CULL_MODE_NONE;
        raster.depth_attachment_format = TextureFormat::TEXTURE_FORMAT_UNKNOW;
        raster.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM};
        raster.descriptor_binding_descs = {{Storage(0, read, ShaderStage::SHADER_STAGE_VERTEX)}};
        state.raster = backend.CreatePipelineResource(raster);
        if (!state.raster.IsValid()) return;
        ++status.live_resources;
        RenderTargetDesc target_desc{kExtent, kExtent};
        target_desc.color_attachments = {{TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM}};
        state.target.Initialize(backend, target_desc);
        if (!state.target.IsValid()) return;
        ++status.live_resources;

        RenderGraphBuilder graph;
        auto arguments = graph.CreateBuffer("CG2.DrawArguments");
        auto dispatch = graph.CreateBuffer("CG2.DispatchArguments");
        auto scratch = graph.CreateBuffer("CG2.Scratch");
        auto vertex_input = graph.ImportBuffer("CG2.Vertices");
        auto index_input = graph.ImportBuffer("CG2.Indices");
        auto output = graph.CreateTexture("CG2.Output");
        const auto pass = [&](const char *name, uint64_t key) {
            RenderGraphPassDesc desc{name}; desc.user_key = key; return graph.AddPass(desc);
        };
        constexpr auto compute = RenderGraphStage::ComputeShader;
        pass("CG2.Reset", 0).Write(arguments, RenderGraphUsage::StorageWrite, {}, compute)
            .Write(dispatch, RenderGraphUsage::StorageWrite, {}, compute).Write(scratch, RenderGraphUsage::StorageWrite, {}, compute);
        pass("CG2.Setup", 1).Write(dispatch, RenderGraphUsage::StorageWrite, {}, compute);
        pass("CG2.Traversal", 2).Read(dispatch, RenderGraphUsage::IndirectArguments, RenderGraphStage::DrawIndirect)
            .Write(scratch, RenderGraphUsage::StorageWrite, {}, compute);
        pass("CG2.Finalization", 3).Read(scratch, RenderGraphUsage::StorageRead, compute)
            .Write(arguments, RenderGraphUsage::StorageWrite, {}, compute);
        pass("CG2.Raster", 4).Read(arguments, RenderGraphUsage::IndirectArguments, RenderGraphStage::DrawIndirect)
            .Read(scratch, RenderGraphUsage::StorageRead, RenderGraphStage::VertexShader)
            .Read(vertex_input, RenderGraphUsage::VertexInput, RenderGraphStage::VertexInput)
            .Read(index_input, RenderGraphUsage::IndexInput, RenderGraphStage::VertexInput)
            .Write(output, RenderGraphUsage::ColorAttachment, RenderGraphAttachmentOp::Clear);
        graph.ExportTexture(graph.CurrentVersion(output), "CG2.Output");
        const auto compiled = graph.Compile();
        if (!compiled.Succeeded()) { status.diagnostic = "Fixture graph compilation failed"; return; }
        RenderGraphBindings bindings;
        std::string error;
        std::vector<RenderGraphResourceHandle> bound;
        for (const auto &p : compiled.graph->Passes())
        for (const auto &use : p.uses)
        {
            if (std::find(bound.begin(), bound.end(), use.handle) != bound.end()) continue;
            bound.push_back(use.handle);
            if (const auto handle = std::get_if<GraphBufferHandle>(&use.handle))
            {
                const size_t index = handle->resource == arguments.resource ? 2 : handle->resource == dispatch.resource ? 3
                    : handle->resource == scratch.resource ? 4 : handle->resource == vertex_input.resource ? 0 : 1;
                if (!bindings.AddBuffers(*handle, RenderFrameResourceRole::SceneGeometry,
                    std::span(&state.buffers[index], 1), error)) { status.diagnostic = error; return; }
            }
            else if (!bindings.AddTexture(use.handle, RenderFrameResourceRole::SceneColor, &state.target, error))
            { status.diagnostic = error; return; }
        }
        const auto set = [&](PipelineHandle pipeline, std::initializer_list<StorageBufferBinding> values) {
            ResourceBindingSetDesc desc;
            for (const auto &value : values) desc.bindings.push_back(value);
            return backend.CreateResourceBindingSet(pipeline, desc);
        };
        const auto a = state.buffers[2], d = state.buffers[3], s = state.buffers[4];
        const std::array sets{
            set(state.compute[0], {{0,0,a,0,80,write},{0,1,d,0,16,write},{0,2,s,0,16,write}}),
            set(state.compute[1], {{0,0,d,0,16,write}}), set(state.compute[2], {{0,0,s,0,16,write}}),
            set(state.compute[3], {{0,0,a,0,80,write},{0,1,s,0,16,read}}),
            set(state.raster, {{0,0,s,0,16,read}})};
        for (auto handle : sets) if (!handle.IsValid()) { status.diagnostic = "Fixture binding creation failed"; return; }
        RenderGraphExecutor executor;
        if (!executor.BeginFrame(*compiled.graph, bindings, *backend.GetCommandRecorder(), nullptr, frame)) return;
        executor.ExecuteRenderer([&](const auto &p) {
            return mode == "skip_producer" && p.user_key == 0 ? RenderGraphPassDisposition::Fail
                                                               : RenderGraphPassDisposition::Record;
        }, [&](const RenderGraphPassContext &context) {
            const auto key = *context.GetPass().user_key;
            auto &recorder = context.GetRecorder();
            if (mode == "fail_producer" && key == 0) return false;
            if (key < 4)
            {
                if (!recorder.BindComputePipeline(state.compute[key]) ||
                    !recorder.BindResourceBindings(state.compute[key], mode == "fail_binding" && key == 2 ? DescriptorSetHandle{} : sets[key]))
                    return false;
                return key == 2 ? recorder.DispatchComputeIndirect(d, 0)
                    : recorder.DispatchCompute({mode == "empty" && key == 1 ? 0u : 1u, 1, 1});
            }
            recorder.SetViewport({0, 0, float(kExtent), float(kExtent)});
            recorder.SetScissor({0, 0, kExtent, kExtent});
            return recorder.BindPipeline(state.raster) && recorder.BindResourceBindings(state.raster, sets[4]) &&
                recorder.BindGeometry({{{0, state.buffers[0], 0}}, {state.buffers[1], 0, IndexElementType::UInt32}}) &&
                recorder.DrawIndexedIndirect(a, mode == "invalid_range" ? 4 : 0, 4);
        });
        const auto result = executor.Finalize();
        if (!result.Succeeded())
        {
            status.state = mode == "normal" || mode == "empty" ? "failed" : "rejected";
            status.diagnostic = result.diagnostic;
            return;
        }
        status.state = "pending_readback";
        status.diagnostic = "GPU result pending";
        state.readback_done = false;
        auto *const readback = backend.GetRenderTargetReadback();
        lock.unlock();
        const bool queued = readback && readback->EnqueueRenderTargetReadback({state.target.GetHandle(), frame},
            [this, mode](RenderTargetReadbackResult result) {
                std::lock_guard guard(impl_->mutex);
                auto &status = impl_->status;
                impl_->readback_done = true;
                status.state = "failed";
                status.diagnostic = result.diagnostic;
                if (!result.IsSuccess()) return;
                for (size_t i = 0; i < result.image.rgba8_pixels.size(); i += 4)
                {
                    const auto *p = result.image.rgba8_pixels.data() + i;
                    if (p[0] == 0 && p[1] == 255 && p[2] == 0) ++status.green_pixels;
                    else if (p[0] || p[1] || p[2]) ++status.other_pixels;
                }
                const bool passed = status.other_pixels == 0 && (mode == "empty" ? status.green_pixels == 0
                    : mode == "normal" && status.green_pixels == 2592);
                status.state = passed ? "passed" : "failed";
                status.diagnostic = passed ? "GPU raster pixels match the expected indirect result" : "Unexpected GPU raster pixels";
            });
        if (!queued)
        {
            lock.lock(); state.readback_done = true;
            status.state = "failed"; status.diagnostic = "Fixture readback enqueue failed";
        }
        }
        catch (const std::exception &error)
        {
            if (!lock.owns_lock()) lock.lock();
            state.readback_done = true;
            status.state = "failed";
            status.diagnostic = error.what();
        }
    }
}
