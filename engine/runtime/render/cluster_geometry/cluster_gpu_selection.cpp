#include "cluster_gpu_selection.h"
#include "cluster_gpu_abi.h"
#include "cluster_gpu_pipeline.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/frame_context.h"
#include "render/render_target.h"
#include "render/render_resource_resolver.h"
#include "render/submitted_transform_history.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/render_world/frustum.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <limits>
#include <iterator>
#include <stdexcept>

namespace kpengine::render
{
    namespace
    {
        constexpr size_t QA = 0, QB = 1, Dispatch = 2, Commands = 3, Draws = 4, Instances = 5, Sections = 6,
                         State = 7, Controls = 8;
        uint64_t Align(uint64_t n)
        {
            if (n > UINT32_MAX - 255)
                throw std::runtime_error("cluster view exceeds uint32 ABI");
            return (n + 255) & ~255ull;
        }
        uint64_t Key(RenderableHandle h)
        {
            return (uint64_t(h.generation) << 32) | h.id;
        }
        bool Eligible(const MeshProxy &p, const data::MeshSection &s, const MaterialSystem &m,
                      const RenderResourceResolver &r)
        {
            const auto instance = p.GetMaterialForSection(s.material_index);
            const auto type = m.GetInstanceTemplate(instance);
            const auto *t = m.FindTemplate(type);
            if (!t || t->shading_model != MaterialShadingModel::StandardPbr ||
                t->pipeline_state.blend_mode != MaterialBlendMode::Opaque ||
                r.UsesBindlessTextures(instance) || !r.FindClusterGpuPipeline(type).IsValid())
                return false;
            const auto cutoff = m.GetParameterValue(instance, m.FindParameterID(type, "alpha_cutoff"));
            return !cutoff || !std::holds_alternative<float>(*cutoff) || std::get<float>(*cutoff) <= 0;
        }
        std::shared_ptr<const asset::ShaderResource> Shader(const PreparedRenderAssetCatalog &a,
                                                            BuiltInRenderAsset role, ShaderStage stage)
        {
            const auto program = a.Get<asset::ShaderProgramResource>(a.GetBuiltIn(role));
            return program ? a.Get<asset::ShaderResource>(
                                 program->GetData(stage, ShaderFormat::SHADER_FORMAT_GLSL))
                           : nullptr;
        }
        std::array<std::array<float, 4>, 6> Planes(const RenderCamera &camera)
        {
            return Frustum::FromViewProjection(camera.GetViewProjectionMatrix()).PackedPlanes();
        }
    } // namespace
    struct ClusterGpuSelection::Impl
    {
        struct Generation
        {
            std::array<graphics::BufferHandle, 9> buffers{};
            std::array<uint64_t, 9> sizes{};
            uint64_t bytes = 0, id = 0;
        };
        struct Retired
        {
            Generation value;
            uint64_t serial = 0;
        };
        struct Entry
        {
            MeshProxy proxy;
            std::shared_ptr<const resource::ClusterProduct> product;
            resource::ClusterCutView view;
            graphics::BufferHandle metadata;
            ClusterGpuControl control;
            uint32_t section_base = 0, command_base = 0, command_count = 0;
            size_t source_index = 0;

            std::array<std::array<FrameResourceBinding, 2>, 4> sets;
            std::vector<ClusterGpuPacket> packets;
        };
        struct ReadbackState
        {
            std::mutex mutex;
            ClusterGpuStatus status;
            bool pending = false;
        };
        std::shared_ptr<ReadbackState> report = std::make_shared<ReadbackState>();
        graphics::RenderBackend *backend = nullptr;
        Generation current;
        std::vector<Retired> retired;
        uint64_t next_generation = 0, handled_request = 0;
        std::vector<Entry> entries;
        uint64_t eligibility_key = 0, topology_key = 0;
        bool topology_valid = false;
        std::vector<size_t> eligible_indices;
        std::array<uint64_t, 9> topology_sizes{};
        std::vector<ClusterGpuSection> section_maps;
        std::vector<graphics::BufferHandle> metadata_buffers;
        std::unordered_map<RenderableHandle, size_t> lookup;
        std::array<graphics::PipelineHandle, 4> pipelines{};
        graphics::PipelineHandle diagnostic_pipeline;
        FullscreenPassResources fullscreen;
        RenderTarget diagnostic_target;
        uint64_t diagnostic_serial = 0, diagnostic_bytes = 0;
        bool ready = false, compare = false;
        ClusterReferenceSettings settings;
        uint64_t frame = 0;
        FrameContext *frame_context = nullptr;
        uint32_t total_commands = 0, total_sections = 0;
        void Release(Generation &g)
        {
            for (auto h : g.buffers)
                if (h.IsValid())
                    backend->DestroyBufferResource(h);
            g = {};
        }
        void Collect()
        {
            const auto completed = backend->GetCompletedSubmissionSerial();
            bool pending;
            { std::lock_guard lock(report->mutex); pending = report->pending; }
            if (diagnostic_bytes > settings.scratch_budget && !pending && completed >= diagnostic_serial)
            {
                diagnostic_target.Cleanup();
                diagnostic_bytes = 0;
            }
            std::erase_if(retired,
                          [&](auto &r)
                          {
                              if (r.serial > completed)
                                  return false;
                              Release(r.value);
                              return true;
                          });
        }
        uint64_t Bytes() const
        {
            uint64_t n = current.bytes + diagnostic_bytes;
            for (const auto &r : retired)
                n += r.value.bytes;
            return n;
        }
        bool Resources(const std::array<uint64_t, 9> &sizes, uint64_t budget, uint64_t other)
        {
            bool fits = current.id != 0;
            for (size_t k = 0; k < 9; ++k)
                fits = fits && current.sizes[k] >= sizes[k];
            if (fits && Bytes() + other <= budget)
                return true;
            if (fits)
            {
                retired.push_back({std::move(current), backend->GetLastSubmittedSerial() + 1});
                current = {};
                return false;
            }
            uint64_t bytes = 0;
            for (auto s : sizes)
                bytes += s * std::max(1u, backend->GetFramesInFlight());
            if (bytes > budget || Bytes() + other > budget - bytes)
                return false;
            Generation next;
            next.sizes = sizes;
            next.bytes = bytes;
            next.id = ++next_generation;
            try
            {
                for (size_t k = 0; k < 9; ++k)
                {
                    const auto usage =
                        graphics::BufferUsage::StorageRead |
                        (k == Instances || k == Sections || k == Controls ? graphics::BufferUsage::None
                                                         : graphics::BufferUsage::StorageWrite) |
                        (k == Commands || k == Dispatch ? graphics::BufferUsage::Indirect
                                                        : graphics::BufferUsage::None);
                    next.buffers[k] = backend->CreateBuffer({graphics::BufferRole::Storage,
                                                             k == Instances || k == Sections || k == Controls
                                                                 ? graphics::BufferUpdateMode::PerFrame
                                                                 : graphics::BufferUpdateMode::GpuOnly,
                                                             size_t(sizes[k]), usage},
                                                            {});
                    if (!next.buffers[k].IsValid())
                        throw std::runtime_error("cluster scratch allocation rejected");
                }
            }
            catch (const std::exception &e)
            {
                Release(next);
                std::lock_guard lock(report->mutex);
                report->status.diagnostic = e.what();
                return false;
            }
            if (current.id)
                retired.push_back({std::move(current), backend->GetLastSubmittedSerial() + 1});
            current = std::move(next);
            return true;
        }
        bool Programs(const PreparedRenderAssetCatalog &assets, RenderResourceResolver &resolver)
        {
            const std::array roles{
                BuiltInRenderAsset::ClusterGpuResetProgram, BuiltInRenderAsset::ClusterGpuSetupProgram,
                BuiltInRenderAsset::ClusterGpuTraverseProgram, BuiltInRenderAsset::ClusterGpuFinalizeProgram};
            for (size_t k = 0; k < 4; ++k)
                if (!pipelines[k].IsValid())
                {
                    const auto shader = Shader(assets, roles[k], ShaderStage::SHADER_STAGE_COMPUTE);
                    if (!shader || !shader->data)
                        return false;
                    pipelines[k] = resolver.GetOrCreateComputePipeline(assets.GetBuiltIn(roles[k]),
                                                                       {shader->data.get(), {cluster_gpu_detail::ComputeLayout(uint32_t(k))}});
                    if (!pipelines[k].IsValid())
                        return false;
                }
            return true;
        }
        bool Record(uint32_t stage, uint32_t parity, const RenderGraphPassContext &context)
        {
            if (!ready)
                return false;
            if (stage == 4)
                return Diagnostic(context);
            if (stage == 0 && settings.fail_reset)
                return false;
            auto &r = context.GetRecorder();
            for (auto &e : entries)
            {
                const auto &set = e.sets[stage][parity];
                if (!r.BindComputePipeline(pipelines[stage]) ||
                    !r.BindResourceBindings(pipelines[stage], set.descriptor_set, set.dynamic_offsets))
                    return false;
                if (stage == 2)
                {
                    if (!r.DispatchComputeIndirect(current.buffers[Dispatch], e.control.queues[3] * 4ull))
                        return false;
                }
                else
                {
                    const uint32_t count =
                        stage == 0
                            ? (std::max(e.command_count, uint32_t(e.product->sections.size())) + 63) / 64
                        : stage == 3 ? uint32_t(e.product->sections.size())
                                     : 1;
                    if (!r.DispatchCompute({count, 1, 1}))
                        return false;
                }
            }
            return true;
        }
        bool Diagnostic(const RenderGraphPassContext &);
        bool PrepareDiagnostic(const PreparedRenderAssetCatalog &);
    };
    ClusterGpuSelection::ClusterGpuSelection() : impl_(std::make_unique<Impl>()) {}
    ClusterGpuSelection::~ClusterGpuSelection() = default;
    void ClusterGpuSelection::RegisterPasses(NativePipelinePassCatalog &catalog)
    {
        cluster_gpu_detail::RegisterPasses(catalog, [this](auto stage, auto parity, const auto &context)
                                           { return impl_->Record(stage, parity, context); });
    }
    std::shared_ptr<const data::PipelineArtifact>
    ClusterGpuSelection::AugmentPipeline(std::shared_ptr<const data::PipelineArtifact> a)
    {
        return cluster_gpu_detail::Augment(std::move(a));
    }
    bool ClusterGpuSelection::Ready() const
    {
        return impl_->ready;
    }
    bool ClusterGpuSelection::Comparing() const
    {
        return impl_->compare;
    }
    std::span<const graphics::BufferHandle> ClusterGpuSelection::Buffers(RenderFrameResourceRole role) const
    {
        if (role == RenderFrameResourceRole::ClusterMetadata)
            return impl_->metadata_buffers;
        if (role < RenderFrameResourceRole::ClusterQueueA || role > RenderFrameResourceRole::ClusterControls)
            return {};
        return std::span(
            &impl_->current.buffers[size_t(role) - size_t(RenderFrameResourceRole::ClusterQueueA)], 1);
    }
    RenderTarget *ClusterGpuSelection::DiagnosticTarget() const
    {
        return &impl_->diagnostic_target;
    }
    graphics::RenderTargetDesc ClusterGpuSelection::DiagnosticDesc() const
    {
        graphics::RenderTargetDesc d{std::max(1u, impl_->diagnostic_target.GetWidth()),
                                     std::max(1u, impl_->diagnostic_target.GetHeight())};
        d.color_attachments = {{TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM}};
        return d;
    }
    ClusterGpuStatus ClusterGpuSelection::Status() const
    {
        std::lock_guard lock(impl_->report->mutex);
        return impl_->report->status;
    }
    const ClusterGpuPacket *ClusterGpuSelection::Find(RenderableHandle h, uint32_t section) const
    {
        const auto i = impl_->lookup.find(h);
        if (!impl_->ready || i == impl_->lookup.end())
            return nullptr;
        const auto &p = impl_->entries[i->second].packets;
        return section < p.size() ? &p[section] : nullptr;
    }
    void ClusterGpuSelection::Cleanup(graphics::RenderBackend &backend)
    {
        auto &s = *impl_;
        s.backend = &backend;
        s.ready = false;
        s.entries.clear();
        s.lookup.clear();
        s.Release(s.current);
        for (auto &r : s.retired)
            s.Release(r.value);
        s.retired.clear();
        s.diagnostic_target.Cleanup();
        if (s.diagnostic_pipeline.IsValid())
            backend.DestroyPipelineResource(s.diagnostic_pipeline);
        s.diagnostic_pipeline = {};
        s.fullscreen.Cleanup(backend);
    }
    bool ClusterGpuSelection::Prepare(graphics::RenderBackend &backend,
                                      const PreparedRenderAssetCatalog &assets,
                                      RenderResourceResolver &resolver, MaterialSystem &materials,
                                      FrameContext &frame, std::span<const MeshProxy> proxies,
                                      const RenderCamera &camera, const ClusterReferenceSettings &settings,
                                      const SubmittedTransformHistory &history)
    {
        auto &s = *impl_;
        try
        {
            s.backend = &backend;
            s.frame_context = &frame;
            s.frame = frame.GetGlobals().frame_number;
            s.settings = settings;
            s.Collect();
            s.ready = s.compare = false;
            {
                std::lock_guard lock(s.report->mutex);
                s.report->status.ready = false;
                s.report->status.instances = s.report->status.bins = s.report->status.indirect_calls = 0;
                s.report->status.scratch_bytes = s.Bytes();
            }
            s.lookup.clear();
            const auto mode = ClusterReferenceSettings::Mode::Gpu;
            if (settings.mode != mode || !backend.GetCapabilities().SupportsComputeIndirect())
            {
                if (s.current.id)
                    s.retired.push_back({std::move(s.current), backend.GetLastSubmittedSerial() + 1});
                s.current = {};
                {
                    std::lock_guard lock(s.report->mutex);
                    s.report->status.scratch_bytes = s.Bytes();
                }
                return false;
            }
            if (settings.scratch_budget > (64ull << 20) ||
                backend.GetCapabilities().max_storage_buffers_per_stage < 9 ||
                backend.GetCapabilities().max_compute_group_count[0] == 0)
            {
                std::lock_guard lock(s.report->mutex);
                s.report->status.diagnostic = "GPU cluster descriptor/dispatch limits unsupported";
                return false;
            }
            const auto mix = [](uint64_t &h, uint64_t value)
            {
                h ^= value;
                h *= 1099511628211ull;
            };
            uint64_t eligible_key = 1469598103934665603ull;
            mix(eligible_key, materials.GetRevision());
            const auto mix_pipeline = [&](MaterialInstanceHandle material)
            {
                const auto pipeline = resolver.FindClusterGpuPipeline(materials.GetInstanceTemplate(material));
                mix(eligible_key, (uint64_t(pipeline.generation) << 32) | pipeline.id);
            };
            for (const auto &p : proxies)
            {
                mix(eligible_key, Key(p.handle));
                mix(eligible_key, (uint64_t(p.mesh.generation) << 32) | p.mesh.id);
                mix(eligible_key, (uint64_t(p.material.generation) << 32) | p.material.id);
                mix(eligible_key, p.flags.visible);
                mix_pipeline(p.material);
                mix(eligible_key, p.section_materials.size());
                for (auto m : p.section_materials)
                {
                    mix(eligible_key, (uint64_t(m.generation) << 32) | m.id);
                    mix_pipeline(m);
                }
            }
            if (eligible_key != s.eligibility_key)
            {
                s.eligible_indices.clear();
                for (size_t i = 0; i < proxies.size(); ++i)
                {
                    const auto &p = proxies[i];
                    const auto *sections = resolver.FindMeshSections(p.mesh);
                    if (p.flags.visible && sections &&
                        sections->size() <= backend.GetCapabilities().max_compute_group_count[0] &&
                        std::all_of(sections->begin(), sections->end(),
                                    [&](const auto &section)
                                    { return Eligible(p, section, materials, resolver); }))
                        s.eligible_indices.push_back(i);
                }
                s.eligibility_key = eligible_key;
            }
            std::vector<MeshProxy> eligible;
            eligible.reserve(s.eligible_indices.size());
            for (auto i : s.eligible_indices)
                eligible.push_back(proxies[i]);
            resolver.Clusters().Prepare(eligible, camera, frame.GetRenderExtent(), settings);
            if (!s.Programs(assets, resolver))
            {
                std::lock_guard lock(s.report->mutex);
                s.report->status.diagnostic = "GPU cluster compute programs unavailable";
                return false;
            }
            uint64_t topology_key = eligible_key;
            for (const auto &p : eligible)
            {
                const auto *draw = resolver.Clusters().Find(p.handle);
                if (draw)
                {
                    mix(topology_key, Key(p.handle));
                    mix(topology_key, draw->generation);
                }
            }
            if (!s.topology_valid || topology_key != s.topology_key)
            {
                s.entries.clear();
                s.section_maps.clear();
                uint64_t queue_words = 0, command_count = 0, section_count = 0;
                for (size_t source_index = 0; source_index < eligible.size(); ++source_index)
                {
                    const auto &p = eligible[source_index];
                    const auto *draw = resolver.Clusters().Find(p.handle);
                    if (!draw)
                        continue;
                    if (draw->generation > UINT32_MAX)
                        throw std::runtime_error("resident generation exceeds GPU ABI");
                    Impl::Entry e;
                    e.source_index = source_index;
                    e.proxy = p;
                    e.product = draw->product;
                    e.view = draw->view;
                    e.metadata = draw->metadata;
                    e.section_base = uint32_t(section_count);
                    e.command_base = uint32_t(command_count);
                    for (const auto &section : e.product->sections)
                        command_count += uint64_t(section.cluster_count) + 1;
                    e.command_count = uint32_t(command_count - e.command_base);
                    section_count += e.product->sections.size();
                    auto &c = e.control;
                    c.counts = {uint32_t(s.entries.size()), uint32_t(e.product->nodes.size()),
                                uint32_t(e.product->clusters.size()), uint32_t(e.product->groups.size())};
                    c.tables = draw->metadata_words;
                    c.ranges = {uint32_t(e.product->roots.size()), uint32_t(e.product->sections.size()),
                                e.section_base, e.command_base};
                    c.queues = {uint32_t(queue_words), uint32_t(e.product->nodes.size()), e.command_count,
                                uint32_t(s.entries.size()) * 4};
                    queue_words += Align(16 + uint64_t(e.product->nodes.size()) * 8) / 4;
                    s.entries.push_back(std::move(e));
                }
                s.total_commands = uint32_t(command_count);
                s.total_sections = uint32_t(section_count);
                const auto n = s.entries.size();
                const std::array<uint64_t, 9> sizes{
                    Align(queue_words * 4),    Align(queue_words * 4),           Align(n * 16),
                    Align(command_count * 20), Align(command_count * 16),        Align(n * 192),
                    Align(section_count * 16), Align(n * 16 + section_count * 4), Align(n * 256)};
                s.topology_sizes = sizes;
                auto &actual = s.topology_sizes;
                for (auto &size : actual)
                    size = std::max(uint64_t{256}, size);
                s.topology_key = topology_key;
                s.topology_valid = true;
            }
            auto actual = s.topology_sizes;
            const auto n = s.entries.size();
            const uint64_t other = resolver.Clusters().Status().scratch_bytes;
            if (!s.Resources(actual, settings.scratch_budget, other))
            {
                s.entries.clear();
                s.topology_valid = false;
                std::lock_guard lock(s.report->mutex);
                s.report->status.ready = false;
                s.report->status.diagnostic =
                    "whole GPU view falls back: active/retiring scratch exceeds budget";
                return false;
            }
            {
                std::lock_guard lock(s.report->mutex);
                s.compare = settings.comparison_request > s.handled_request && !s.report->pending;
            }
            if (s.compare && !s.PrepareDiagnostic(assets))
                s.compare = false;
            std::vector<ClusterGpuInstance> instances;
            std::vector<std::byte> controls(n * 256);
            auto &maps = s.section_maps;
            const bool rebuild_packets =
                !s.entries.empty() &&
                (s.entries[0].packets.empty() || s.entries[0].packets[0].generation != s.current.id);
            if (rebuild_packets)
                maps.clear();
            const auto planes = Planes(camera);
            for (auto &e : s.entries)
            {
                e.proxy = eligible[e.source_index];
                const auto *draw = resolver.Clusters().Find(e.proxy.handle);
                e.view = draw->view;
                ClusterGpuInstance instance{};
                instance.object.model = Matrix4f::MakeTransformMatrix(e.proxy.world_transform).Transpose();
                const auto previous = history.FindPrevious(e.proxy.handle);
                instance.object.previous_submitted_model =
                    previous ? Matrix4f::MakeTransformMatrix(*previous).Transpose() : instance.object.model;
                instance.object.temporal_state = {previous ? 1.f : 0.f, 0, 0, 0};
                instance.object.temporal_identity = PackTemporalIdentity(e.proxy.handle.id + 1);
                instance.identity = {e.proxy.handle.id, e.proxy.handle.generation, e.proxy.mesh.id,
                                     uint32_t(draw->generation)};
                instance.ranges = {e.section_base, e.command_base, e.proxy.flags.selected ? 1u : 0u, 0};
                instances.push_back(instance);
                uint32_t base = e.command_base;
                if (rebuild_packets)
                    e.packets.clear();
                if (rebuild_packets)
                    for (const auto &section : e.product->sections)
                    {
                        maps.push_back({base, section.cluster_count, section.rescue_first_index,
                                        section.rescue_index_count});
                        e.packets.push_back(
                            {draw->geometry, s.current.buffers[Commands], s.current.buffers[Instances],
                             s.current.buffers[Draws], base, section.cluster_count + 1, s.current.id,
                             size_t(s.current.sizes[Instances]), size_t(s.current.sizes[Draws])});
                        base += section.cluster_count + 1;
                    }
                auto &c = e.control;
                for (size_t k = 0; k < 3; ++k)
                {
                    c.camera_threshold[k] = float(e.view.camera[k]);
                    c.forward_near[k] = float(e.view.forward[k]);
                }
                c.camera_threshold[3] = float(settings.threshold);
                c.forward_near[3] = float(e.view.near_distance);
                c.projection = {float(e.view.height), float(e.view.projection_y), float(e.view.scale),
                                e.view.orthographic ? 1.f : 0.f};
                c.planes = planes;
                c.policy = {settings.queue_limit, settings.command_limit, settings.gpu_full_detail ? 1u : 0u,
                            settings.frustum_culling ? 1u : 0u};
                c.epoch = {uint32_t(s.frame), uint32_t(n), uint32_t(draw->generation),
                           backend.GetCapabilities().max_compute_group_count[0]};
                e.view.full_detail = settings.gpu_full_detail;
                e.view.threshold = settings.threshold;
                std::memcpy(controls.data() + c.counts[0] * 256, &c, sizeof(c));
            }
            if (!instances.empty() && !backend.WriteFrameBuffer(s.current.buffers[Instances], 0,
                                                                std::as_bytes(std::span(instances))))
                throw std::runtime_error("GPU instance upload failed");
            if (!controls.empty() && !backend.WriteFrameBuffer(s.current.buffers[Controls], 0, controls))
                throw std::runtime_error("GPU view-control upload failed");
            if (!maps.empty() &&
                !backend.WriteFrameBuffer(s.current.buffers[Sections], 0, std::as_bytes(std::span(maps))))
                throw std::runtime_error("GPU section upload failed");
            for (auto &e : s.entries)
            {
                const auto &c = e.control;
                const auto *draw = resolver.Clusters().Find(e.proxy.handle);
                for (uint32_t stage = 0; stage < 4; ++stage)
                    for (uint32_t parity = 0; parity < 2; ++parity)
                    {
                        using graphics::StorageBufferBinding;
                        constexpr auto rw = graphics::StorageBindingAccess::ReadWrite,
                                       ro = graphics::StorageBindingAccess::ReadOnly;
                        const auto &b = s.current.buffers;
                        std::vector<graphics::ResourceBinding> bindings{
                            StorageBufferBinding{0, 0, e.metadata, 0, size_t(draw->metadata_bytes), ro},
                            StorageBufferBinding{0, 1, b[Instances], 0, size_t(s.current.sizes[Instances]),
                                                 ro},
                            StorageBufferBinding{0, 2, b[Controls], size_t(c.counts[0]) * 256, sizeof(c), ro},
                            StorageBufferBinding{0, 3, b[parity ? QB : QA], 0, size_t(s.current.sizes[QA]),
                                                 rw},
                            StorageBufferBinding{0, 4, b[parity ? QA : QB], 0, size_t(s.current.sizes[QB]),
                                                 rw},
                            StorageBufferBinding{0, 5, b[Commands], 0, size_t(s.current.sizes[Commands]), rw},
                            StorageBufferBinding{0, 6, b[Draws], 0, size_t(s.current.sizes[Draws]), rw},
                            StorageBufferBinding{0, 7, b[State], 0, size_t(s.current.sizes[State]), rw},
                            StorageBufferBinding{0, 8, b[Sections], 0, size_t(s.current.sizes[Sections]), ro},
                            StorageBufferBinding{0, 9, b[Dispatch], 0, size_t(s.current.sizes[Dispatch]),
                                                 rw}};
                        const auto &layout = cluster_gpu_detail::ComputeLayout(stage);
                        std::erase_if(bindings, [&](const auto &binding)
                        {
                            const auto index = std::get<StorageBufferBinding>(binding).binding;
                            return std::none_of(layout.begin(), layout.end(),
                                [&](const auto &desc) { return desc.binding == index; });
                        });
                        e.sets[stage][parity] = {frame.AllocateResourceBindingSet(
                            s.pipelines[stage], {0, std::move(bindings), false}), {}};
                        if (!e.sets[stage][parity].IsValid())
                            throw std::runtime_error("GPU frame binding failed at stage " + std::to_string(stage));
                    }
            }
            for (size_t i = 0; i < s.entries.size(); ++i)
                s.lookup.emplace(s.entries[i].proxy.handle, i);
            s.metadata_buffers.clear();
            for (const auto &e : s.entries)
                if (std::find(s.metadata_buffers.begin(), s.metadata_buffers.end(), e.metadata) ==
                    s.metadata_buffers.end())
                    s.metadata_buffers.push_back(e.metadata);
            if (s.metadata_buffers.empty())
                s.metadata_buffers.push_back(s.current.buffers[Instances]);
            s.ready = true;
            {
                std::lock_guard lock(s.report->mutex);
                auto &r = s.report->status;
                r.ready = true;
                r.frame = s.frame;
                r.instances = n;
                r.bins = s.total_sections;
                r.indirect_calls = 0;
                const auto limit = std::max(1u, backend.GetCapabilities().max_draw_indirect_count);
                for (const auto &entry : s.entries)
                    for (const auto &packet : entry.packets)
                        r.indirect_calls += 1 + (packet.command_count - 1) / limit;
                r.scratch_bytes = s.Bytes() + other;
                if (r.comparison != "failed" && r.comparison != "numeric_tie")
                    r.diagnostic.clear();
            }
            return true;
        }
        catch (const std::exception &error)
        {
            s.ready = s.compare = false;
            s.entries.clear();
            s.lookup.clear();
            s.topology_valid = false;
            std::lock_guard lock(s.report->mutex);
            s.report->status.ready = false;
            s.report->status.diagnostic = error.what();
            return false;
        }
    }
    bool ClusterGpuSelection::Impl::PrepareDiagnostic(const PreparedRenderAssetCatalog &assets)
    {
        const uint32_t width = 1024, height = std::max(1u, (total_commands + width - 1) / width);
        const uint64_t bytes = Align(uint64_t(width) * height * 4);
        if (diagnostic_target.IsValid() &&
            (diagnostic_target.GetHeight() != height || diagnostic_target.GetWidth() != width))
        {
            if (backend->GetCompletedSubmissionSerial() < diagnostic_serial)
                return false;
            diagnostic_target.Cleanup();
            diagnostic_bytes = 0;
        }
        if (!diagnostic_target.IsValid())
        {
            if (bytes > settings.scratch_budget || Bytes() > settings.scratch_budget - bytes)
                return false;
            graphics::RenderTargetDesc d{width, height};
            d.color_attachments = {{TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM}};
            diagnostic_target.Initialize(*backend, d);
            if (!diagnostic_target.IsValid())
                return false;
            diagnostic_bytes = bytes;
        }
        if (!diagnostic_pipeline.IsValid())
        {
            const auto v = Shader(assets, BuiltInRenderAsset::ClusterGpuReadbackProgram,
                                  ShaderStage::SHADER_STAGE_VERTEX);
            const auto f = Shader(assets, BuiltInRenderAsset::ClusterGpuReadbackProgram,
                                  ShaderStage::SHADER_STAGE_FRAGMENT);
            if (!v || !f || !v->data || !f->data)
                return false;
            auto d = FullscreenPassResources::DescribePipeline(*v->data, *f->data);
            d.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM};
            d.descriptor_binding_descs = {
                {{0, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER,
                  ShaderStage::SHADER_STAGE_FRAGMENT, graphics::StorageBindingAccess::ReadOnly},
                 {1, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC,
                  ShaderStage::SHADER_STAGE_FRAGMENT}}};
            diagnostic_pipeline = backend->CreatePipelineResource(d);
            if (!diagnostic_pipeline.IsValid())
                return false;
        }
        return fullscreen.Initialize(*backend);
    }
    bool ClusterGpuSelection::Impl::Diagnostic(const RenderGraphPassContext &context)
    {
        if (!compare || !frame_context)
            return false;
        const std::array<uint32_t, 4> dimensions{diagnostic_target.GetWidth(), diagnostic_target.GetHeight(),
                                                 total_commands, 0};
        const auto uniform = frame_context->UpdateStableUniform(0x434734444941474eull, dimensions);
        if (!uniform.IsValid())
            return false;
        const FrameResourceBinding set{frame_context->AllocateResourceBindingSet(diagnostic_pipeline,
            {0, {graphics::StorageBufferBinding{0, 0, current.buffers[Draws], 0, size_t(current.sizes[Draws]),
                                              graphics::StorageBindingAccess::ReadOnly},
                 graphics::UniformBufferBinding{0, 1, uniform.buffer, 0, uniform.range}}, false}),
            {uint32_t(uniform.offset)}};
        auto &r = context.GetRecorder();
        if (!set.IsValid() || !r.BindPipeline(diagnostic_pipeline) ||
            !r.BindResourceBindings(diagnostic_pipeline, set.descriptor_set, set.dynamic_offsets))
            return false;
        r.SetViewport({0, 0, float(dimensions[0]), float(dimensions[1])});
        r.SetScissor({0, 0, dimensions[0], dimensions[1]});
        r.BindMesh(fullscreen.Mesh());
        r.DrawIndexed(3);
        struct Snapshot
        {
            std::shared_ptr<const resource::ClusterProduct> product;
            resource::ClusterCutView view;
            uint32_t first, count;
            bool culling = false;
            std::array<std::array<float, 4>, 6> planes{};
        };
        std::vector<Snapshot> snapshots;
        for (const auto &e : entries)
            snapshots.push_back({e.product, e.view, e.command_base, e.command_count, e.control.policy[3] != 0,
                                 e.control.planes});
        const auto request = settings.comparison_request, captured_frame = frame;
        handled_request = request;
        diagnostic_serial = backend->GetLastSubmittedSerial() + 1;
        {
            std::lock_guard lock(report->mutex);
            auto &s = report->status;
            s.comparison = "pending";
            s.comparison_request = request;
            s.comparison_frame = frame;
            report->pending = true;
        }
        const auto shared = report;
        auto *readback = backend->GetRenderTargetReadback();
        const bool queued =
            readback &&
            readback->EnqueueRenderTargetReadback(
                {diagnostic_target.GetHandle(), frame},
                [shared, snapshots = std::move(snapshots), request,
                 captured_frame](graphics::RenderTargetReadbackResult result)
                {
                    ClusterGpuStatus outcome;
                    outcome.comparison = "passed";
                    outcome.comparison_request = request;
                    outcome.comparison_frame = captured_frame;
                    try
                    {
                        if (!result.IsSuccess() || result.image.frame_number != captured_frame)
                            throw std::runtime_error("GPU comparison readback failed or stale");
                        const auto &pixels = result.image.rgba8_pixels;
                        for (const auto &snapshot : snapshots)
                        {
                            std::vector<uint32_t> cut;
                            uint32_t rescues = 0;
                            for (uint32_t i = 0; i < snapshot.count; ++i)
                            {
                                const uint64_t at = uint64_t(snapshot.first + i) * 4;
                                if (at + 4 > pixels.size())
                                    throw std::runtime_error("GPU comparison image truncated");
                                const uint32_t word = uint32_t(pixels[at]) | (uint32_t(pixels[at + 1]) << 8) |
                                                      (uint32_t(pixels[at + 2]) << 16) |
                                                      (uint32_t(pixels[at + 3]) << 24);
                                if (word == UINT32_MAX)
                                    ++rescues;
                                else if (word)
                                    cut.push_back(word - 1);
                            }
                            if (rescues)
                            {
                                const auto expected = std::count_if(
                                    snapshot.product->sections.begin(), snapshot.product->sections.end(),
                                    [](const auto &s) { return s.rescue_index_count != 0; });
                                if (!cut.empty() || rescues != expected)
                                    throw std::runtime_error(
                                        "GPU rescue contains partial cluster work or missing sections");
                                ++outcome.rescue_instances;
                                continue;
                            }
                            std::sort(cut.begin(), cut.end());
                            if (!snapshot.culling)
                                resource::ValidateClusterReplacementCoverage(*snapshot.product, cut);
                            auto flat = resource::SelectClusterCutFlat(*snapshot.product, snapshot.view),
                                 bvh = resource::SelectClusterCutBvh(*snapshot.product, snapshot.view);
                            if (flat != bvh)
                                throw std::runtime_error("independent CPU oracles disagree");
                            if (snapshot.culling)
                            {
                                std::erase_if(flat,
                                              [&](uint32_t id)
                                              {
                                                  const auto &b = snapshot.product->clusters[id].bounds;
                                                  std::array<double, 3> center{};
                                                  for (size_t r = 0; r < 3; ++r)
                                                  {
                                                      center[r] = snapshot.view.object_to_world[r * 4 + 3];
                                                      for (size_t k = 0; k < 3; ++k)
                                                          center[r] +=
                                                              snapshot.view.object_to_world[r * 4 + k] *
                                                              b.center[k];
                                                  }
                                                  const double radius = b.radius * snapshot.view.scale;
                                                  for (const auto &p : snapshot.planes)
                                                  {
                                                      double d = p[3];
                                                      for (size_t k = 0; k < 3; ++k)
                                                          d += p[k] * center[k];
                                                      if (d < -radius - 1e-5 * (std::abs(d) + radius + 1))
                                                          return true;
                                                  }
                                                  return false;
                                              });
                            }
                            if (cut != flat)
                            {
                                std::vector<uint32_t> difference;
                                std::set_symmetric_difference(cut.begin(), cut.end(), flat.begin(),
                                                              flat.end(), std::back_inserter(difference));
                                const double epsilon = 32 * std::numeric_limits<float>::epsilon() *
                                                       std::max(1., snapshot.view.threshold);
                                for (auto id : difference)
                                {
                                    const auto &c = snapshot.product->clusters.at(id);
                                    bool tie = false;
                                    for (auto g : {c.group, c.refined_group})
                                        if (g != resource::kClusterInvalid)
                                        {
                                            const auto &group = snapshot.product->groups.at(g);
                                            tie = tie ||
                                                  std::abs(resource::ClusterProjectedError(
                                                               group.bounds, group.error, snapshot.view) -
                                                           snapshot.view.threshold) <= epsilon;
                                        }
                                    if (!tie)
                                        throw std::runtime_error("GPU cluster identity differs from CPU away "
                                                                 "from FP32 threshold ties");
                                }
                                outcome.comparison = "numeric_tie";
                                outcome.diagnostic = "Complete valid alternative cut; repeat at threshold "
                                                     "offset beyond 32 float eps";
                            }
                            outcome.selected_clusters += cut.size();
                            for (auto c : cut)
                                outcome.selected_triangles += snapshot.product->clusters[c].index_count / 3;
                            ++outcome.compared_instances;
                        }
                    }
                    catch (const std::exception &e)
                    {
                        outcome.comparison = "failed";
                        outcome.diagnostic = e.what();
                    }
                    std::lock_guard lock(shared->mutex);
                    auto &s = shared->status;
                    s.comparison = outcome.comparison;
                    s.comparison_request = outcome.comparison_request;
                    s.comparison_frame = outcome.comparison_frame;
                    s.selected_clusters = outcome.selected_clusters;
                    s.selected_triangles = outcome.selected_triangles;
                    s.rescue_instances = outcome.rescue_instances;
                    s.compared_instances = outcome.compared_instances;
                    s.diagnostic = outcome.diagnostic;
                    shared->pending = false;
                });
        if (!queued)
        {
            std::lock_guard lock(report->mutex);
            report->pending = false;
            report->status.comparison = "failed";
            report->status.diagnostic = "GPU comparison enqueue failed";
            return false;
        }
        return true;
    }

} // namespace kpengine::render
