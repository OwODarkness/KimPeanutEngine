#include "render_graph_executor.h"

#include <algorithm>
#include <array>
#include <exception>
#include <chrono>
#include <cmath>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

namespace kpengine::render
{
    namespace
    {
        using ObservationClock = std::chrono::steady_clock;
        double ElapsedMs(ObservationClock::time_point since)
        { return std::chrono::duration<double, std::milli>(ObservationClock::now() - since).count(); }

        class PassObservationScope
        {
        public:
            PassObservationScope(GraphPassObservation &observation, graphics::CommandRecorder *recorder, double &overhead)
                : observation_(observation), recorder_(recorder), overhead_(overhead), start_(ObservationClock::now())
            {
                if (recorder_) before_ = recorder_->GetProfileCounters();
                overhead_ += ElapsedMs(start_);
            }
            ~PassObservationScope()
            {
                observation_.cpu_time_ms = ElapsedMs(start_);
                const auto overhead_started = ObservationClock::now();
                if (!recorder_ || !recorder_->HasProfileCounters())
                { overhead_ += ElapsedMs(overhead_started); return; }
                const auto after = recorder_->GetProfileCounters();
                bool reset = false;
                auto difference = [&](auto end, auto begin) {
                    if (end < begin) { reset = true; return decltype(end){}; }
                    return end - begin;
                };
                observation_.work.pipeline_bind_requests = difference(after.pipeline_bind_requests, before_.pipeline_bind_requests);
                observation_.work.pipeline_bind_emitted = difference(after.pipeline_bind_emitted, before_.pipeline_bind_emitted);
                observation_.work.mesh_bind_requests = difference(after.mesh_bind_requests, before_.mesh_bind_requests);
                observation_.work.mesh_bind_emitted = difference(after.mesh_bind_emitted, before_.mesh_bind_emitted);
                observation_.work.resource_binding_bind_requests = difference(after.resource_binding_bind_requests, before_.resource_binding_bind_requests);
                observation_.work.resource_binding_bind_emitted = difference(after.resource_binding_bind_emitted, before_.resource_binding_bind_emitted);
                observation_.work.draw_calls_emitted = difference(after.draw_calls_emitted, before_.draw_calls_emitted);
                observation_.work.instances_emitted = difference(after.instances_emitted, before_.instances_emitted);
                observation_.work.indices_emitted = difference(after.indices_emitted, before_.indices_emitted);
                observation_.work.ray_dispatches_emitted = difference(after.ray_dispatches_emitted, before_.ray_dispatches_emitted);
                observation_.work.acceleration_structure_builds_emitted = difference(after.acceleration_structure_builds_emitted, before_.acceleration_structure_builds_emitted);
                observation_.work.pipeline_validation_cpu_ms = difference(after.pipeline_validation_cpu_ms, before_.pipeline_validation_cpu_ms);
                observation_.work.pipeline_validation_calls = difference(after.pipeline_validation_calls, before_.pipeline_validation_calls);
                observation_.counter_reset = reset;
                observation_.work_available = !reset;
                overhead_ += ElapsedMs(overhead_started);
            }
        private:
            GraphPassObservation &observation_;
            graphics::CommandRecorder *recorder_;
            graphics::CommandRecorderProfileCounters before_;
            double &overhead_;
            ObservationClock::time_point start_;
        };

        class GraphPassRecorder final : public graphics::CommandRecorder
        {
        public:
            GraphPassRecorder(const CompiledRenderGraph::Pass &pass,
                              const RenderGraphBindings &bindings, graphics::CommandRecorder &recorder)
                : pass_(pass), bindings_(bindings), recorder_(recorder)
            {
                for (const auto &resource : bindings_.Resources())
                {
                    if (const auto *buffers = std::get_if<std::vector<graphics::BufferHandle>>(&resource.physical))
                        for (auto handle : *buffers) buffer_permissions_.try_emplace(handle);
                    if (const auto *structures = std::get_if<std::vector<graphics::AccelerationStructureHandle>>(&resource.physical))
                        for (auto handle : *structures) structure_permissions_.try_emplace(handle);
                    for (uint32_t index = 0; index <= resource.color_textures.size(); ++index)
                    {
                        const bool depth = index == resource.color_textures.size();
                        const auto texture = depth ? resource.sampled_depth : resource.color_textures[index];
                        if (!texture.IsValid()) continue;
                        auto &permissions = texture_permissions_[texture];
                        for (const auto &use : pass_.uses)
                        {
                            if (use.handle != resource.logical || (!use.scope.all &&
                                !(depth ? use.scope.depth : (use.scope.color_mask & (1u << index)) != 0)))
                                continue;
                            if (use.access == RenderGraphAccess::Read && use.usage == RenderGraphUsage::Sampled)
                                permissions |= 1u;
                            if (use.access == RenderGraphAccess::Read && use.usage == RenderGraphUsage::StorageRead)
                                permissions |= 2u;
                            if (use.access == RenderGraphAccess::Write && use.usage == RenderGraphUsage::StorageWrite)
                                permissions |= 4u;
                        }
                    }
                }
                for (const auto &use : pass_.uses)
                {
                    if (const auto *buffer = std::get_if<GraphBufferHandle>(&use.handle))
                        for (auto handle : bindings_.ResolveBuffers(*buffer)) buffer_permissions_[handle].Add(use);
                    if (const auto *structure = std::get_if<GraphAccelerationStructureHandle>(&use.handle))
                        for (auto handle : bindings_.ResolveAccelerationStructures(*structure)) structure_permissions_[handle].Add(use);
                }
            }

            bool BeginRenderTarget(graphics::RenderTargetHandle) override { return Reject(); }
            bool BeginRenderTargetWithColorLoad(graphics::RenderTargetHandle, graphics::RenderTargetLoadOp) override { return Reject(); }
            bool BeginPresentation(const std::array<float, 4> *) override { return Reject(); }
            void EndRenderTarget() override { Reject(); }
            bool RequireRenderTargetUsage(graphics::RenderTargetHandle, graphics::ResourceUsage,
                                           graphics::RenderTargetAttachmentScope) override { return Reject(); }
            bool RequireBufferUsage(graphics::BufferHandle, graphics::ResourceUsage) override { return Reject(); }
            bool RequireAccelerationStructureUsage(graphics::AccelerationStructureHandle,
                                                    graphics::ResourceUsage) override { return Reject(); }
            bool BindPipeline(graphics::PipelineHandle pipeline) override
            {
                return Accept(recorder_.BindPipeline(pipeline));
            }
            bool BindComputePipeline(graphics::PipelineHandle pipeline) override
            { return !failed_ && Accept(recorder_.BindComputePipeline(pipeline)); }
            bool DispatchCompute(const graphics::DispatchArguments &groups) override
            { return !failed_ && Accept(recorder_.DispatchCompute(groups)); }
            bool DispatchComputeIndirect(graphics::BufferHandle buffer, size_t offset) override
            {
                if (failed_ || !AllowsGroup(buffer, RenderGraphAccess::Read, RenderGraphUsage::IndirectArguments,
                                            RenderGraphStage::DrawIndirect)) return Reject();
                return Accept(recorder_.DispatchComputeIndirect(buffer, offset));
            }
            bool DrawIndexedIndirect(graphics::BufferHandle buffer, size_t offset, uint32_t count, uint32_t stride) override
            {
                if (failed_ || !AllowsGroup(buffer, RenderGraphAccess::Read, RenderGraphUsage::IndirectArguments,
                                            RenderGraphStage::DrawIndirect)) return Reject();
                return Accept(recorder_.DrawIndexedIndirect(buffer, offset, count, stride));
            }
            void BindMesh(graphics::MeshHandle mesh) override
            {
                if (!pass_.retained_external_reads) { Reject(); return; }
                recorder_.BindMesh(mesh);
                Accept(!recorder_.HasRecordingFailure());
            }
            bool BindGeometry(const graphics::GeometryView &geometry) override
            {
                for (const auto &vertex : geometry.vertices)
                    if (!AllowsGroup(vertex.buffer, RenderGraphAccess::Read, RenderGraphUsage::VertexInput,
                                      RenderGraphStage::VertexInput)) return Reject();
                if (!AllowsGroup(geometry.indices.buffer, RenderGraphAccess::Read, RenderGraphUsage::IndexInput,
                                  RenderGraphStage::VertexInput)) return Reject();
                return Accept(recorder_.BindGeometry(geometry));
            }
            bool BindResourceBindings(graphics::PipelineHandle pipeline,
                                       graphics::DescriptorSetHandle handle,
                                       const graphics::DynamicUniformOffsets &offsets) override
            {
                if (!validated_bindings_.contains(handle))
                {
                    const auto *description = recorder_.GetResourceBindings(handle);
                    if (!description || !Validate(description->bindings) || !ValidateStorageStages(pipeline, *description)) return Reject();
                    validated_bindings_.insert(handle);
                }
                return Accept(recorder_.BindResourceBindings(pipeline, handle, offsets));
            }
            bool BindRayTracingPipeline(graphics::RayTracingPipelineHandle pipeline) override
            {
                return Accept(recorder_.BindRayTracingPipeline(pipeline));
            }
            bool BindRayTracingResourceBindings(graphics::DescriptorSetHandle handle) override
            {
                const auto *description = recorder_.GetRayTracingBindings(handle);
                return description && Validate(description->bindings)
                    ? Accept(recorder_.BindRayTracingResourceBindings(handle)) : Reject();
            }
            bool DispatchRays(const graphics::RayTracingDispatchDesc &dispatch) override
            {
                const auto *description = recorder_.GetRayTracingBindings(dispatch.bindings);
                if (!description || !Validate(description->bindings)) return Reject();
                return Accept(recorder_.DispatchRays(dispatch));
            }
            bool BuildAccelerationStructures(std::span<const graphics::RayTracingBuildDesc>) override
            {
                return Reject();
            }
            bool BuildAccelerationStructures(std::span<const graphics::RayTracingBuildDesc> builds,
                                             const graphics::RayTracingBuildResources &resources) override
            {
                for (const auto &build : builds)
                {
                    if (!AllowsStructure(build.target, RenderGraphAccess::Write)) return Reject();
                    for (const auto &geometry : build.geometries)
                        if (!AllowsGroup(geometry.vertex_buffer, RenderGraphAccess::Read,
                                         RenderGraphUsage::AccelerationStructureBuildInput) ||
                            !AllowsGroup(geometry.index_buffer, RenderGraphAccess::Read,
                                         RenderGraphUsage::AccelerationStructureBuildInput)) return Reject();
                    for (const auto &instance : build.instances)
                        if (!AllowsGroup(instance.bottom_level, RenderGraphAccess::Read,
                                         RenderGraphUsage::AccelerationStructureBuildInput)) return Reject();
                }
                for (auto buffer : resources.instance_inputs)
                    if (!AllowsGroup(buffer, RenderGraphAccess::Read,
                                     RenderGraphUsage::AccelerationStructureBuildInput)) return Reject();
                for (auto buffer : resources.scratch_buffers)
                    if (!AllowsGroup(buffer, RenderGraphAccess::Write, RenderGraphUsage::StorageWrite)) return Reject();
                return Accept(recorder_.BuildAccelerationStructures(builds, resources));
            }
            void SetViewport(const graphics::Viewport &viewport) override { recorder_.SetViewport(viewport); }
            void SetScissor(const graphics::Scissor &scissor) override { recorder_.SetScissor(scissor); }
            void DrawIndexed(uint32_t count, uint32_t instances, uint32_t first,
                             int32_t offset, uint32_t first_instance) override
            {
                if (failed_) return;
                recorder_.DrawIndexed(count, instances, first, offset, first_instance);
                Accept(!recorder_.HasRecordingFailure());
            }
            bool HasProfileCounters() const noexcept override { return recorder_.HasProfileCounters(); }
            graphics::CommandRecorderProfileCounters GetProfileCounters() const override
            {
                return recorder_.GetProfileCounters();
            }
            bool HasRecordingFailure() const noexcept override { return failed_; }

        private:
            bool ValidateStorageStages(graphics::PipelineHandle pipeline, const graphics::ResourceBindingSetDesc &set) const
            {
                const auto *layouts = recorder_.GetPipelineBindings(pipeline);
                if (!layouts) return true;
                if (set.set >= layouts->size()) return false;
                for (const auto &value : set.bindings)
                {
                    const auto *storage = std::get_if<graphics::StorageBufferBinding>(&value);
                    if (!storage) continue;
                    const auto &layout = (*layouts)[set.set];
                    const auto found = std::find_if(layout.begin(), layout.end(), [&](const auto &item) { return item.binding == storage->binding; });
                    if (found == layout.end()) return false;
                    const auto allows = [&](RenderGraphStage stage) {
                        return (storage->access == graphics::StorageBindingAccess::WriteOnly ||
                            AllowsGroup(storage->buffer, RenderGraphAccess::Read, RenderGraphUsage::StorageRead, stage)) &&
                            (storage->access == graphics::StorageBindingAccess::ReadOnly ||
                            AllowsGroup(storage->buffer, RenderGraphAccess::Write, RenderGraphUsage::StorageWrite, stage));
                    };
                    switch (found->stage_flag)
                    {
                    case ShaderStage::SHADER_STAGE_COMPUTE: if (!allows(RenderGraphStage::ComputeShader)) return false; break;
                    case ShaderStage::SHADER_STAGE_VERTEX: if (!allows(RenderGraphStage::VertexShader)) return false; break;
                    case ShaderStage::SHADER_STAGE_FRAGMENT: if (!allows(RenderGraphStage::FragmentShader)) return false; break;
                    case ShaderStage::SHADER_STAGE_VERTEX_FRAGMENT:
                        if (!allows(RenderGraphStage::VertexShader) || !allows(RenderGraphStage::FragmentShader)) return false; break;
                    default: return false;
                    }
                }
                return true;
            }
            bool Reject() { failed_ = true; return false; }
            bool Accept(bool result) { failed_ = failed_ || !result; return result; }

            bool AllowsTexture(graphics::TextureHandle texture, uint8_t permission) const
            {
                const auto found = texture_permissions_.find(texture);
                if (found != texture_permissions_.end()) return (found->second & permission) != 0;
                return permission == 1 && pass_.retained_external_reads;
            }

            template <typename Handle>
            bool AllowsGroup(Handle handle, RenderGraphAccess access,
                             RenderGraphUsage usage = RenderGraphUsage::Undefined,
                             RenderGraphStage stage = RenderGraphStage::None) const
            {
                const auto &permissions = [&]() -> const auto &
                {
                    if constexpr (std::is_same_v<Handle, graphics::BufferHandle>) return buffer_permissions_;
                    else return structure_permissions_;
                }();
                const auto found = permissions.find(handle);
                if (found != permissions.end()) return found->second.Allows(access, usage, stage);
                return pass_.retained_external_reads && access == RenderGraphAccess::Read &&
                    (usage == RenderGraphUsage::Undefined || usage == RenderGraphUsage::StorageRead ||
                     usage == RenderGraphUsage::VertexInput || usage == RenderGraphUsage::IndexInput);
            }
            bool AllowsStructure(graphics::AccelerationStructureHandle handle, RenderGraphAccess access) const
            {
                return AllowsGroup(handle, access, access == RenderGraphAccess::Read
                    ? RenderGraphUsage::AccelerationStructureRead : RenderGraphUsage::AccelerationStructureBuildOutput);
            }
            template <typename Binding>
            bool AllowsBinding(const Binding &binding) const
            {
                if constexpr (std::is_same_v<Binding, graphics::SampledTextureBinding>)
                    return AllowsTexture(binding.texture, 1);
                else if constexpr (std::is_same_v<Binding, graphics::RayTracingStorageTextureBinding>)
                    return (binding.access == graphics::StorageBindingAccess::WriteOnly || AllowsTexture(binding.texture, 2)) &&
                           (binding.access == graphics::StorageBindingAccess::ReadOnly || AllowsTexture(binding.texture, 4));
                else if constexpr (std::is_same_v<Binding, graphics::AccelerationStructureBinding> ||
                                   std::is_same_v<Binding, graphics::RayTracingAccelerationStructureBinding>)
                    return AllowsStructure(binding.acceleration_structure, RenderGraphAccess::Read);
                else if constexpr (std::is_same_v<Binding, graphics::StorageBufferBinding>)
                    return (binding.access == graphics::StorageBindingAccess::WriteOnly ||
                            AllowsGroup(binding.buffer, RenderGraphAccess::Read, RenderGraphUsage::StorageRead)) &&
                           (binding.access == graphics::StorageBindingAccess::ReadOnly ||
                            AllowsGroup(binding.buffer, RenderGraphAccess::Write, RenderGraphUsage::StorageWrite,
                                        RenderGraphStage::ComputeShader));
                else if constexpr (std::is_same_v<Binding, graphics::RayTracingStorageBufferBinding>)
                    return (binding.access == graphics::StorageBindingAccess::WriteOnly ||
                            AllowsGroup(binding.buffer, RenderGraphAccess::Read, RenderGraphUsage::StorageRead)) &&
                           (binding.access == graphics::StorageBindingAccess::ReadOnly ||
                            AllowsGroup(binding.buffer, RenderGraphAccess::Write, RenderGraphUsage::StorageWrite));
                else
                    return pass_.retained_external_reads;
            }
            template <typename Binding>
            bool Validate(const std::vector<Binding> &bindings) const
            {
                return std::all_of(bindings.begin(), bindings.end(), [&](const auto &binding) {
                    return std::visit([&](const auto &value) { return AllowsBinding(value); }, binding);
                });
            }
            struct GroupPermissions
            {
                static constexpr size_t usage_count = size_t(RenderGraphUsage::IndexInput) + 1;
                static_assert(size_t(RenderGraphStage::VertexInput) < 8);
                std::array<uint8_t, usage_count * 2> stages{};
                void Add(const RenderGraphResourceUse &use)
                {
                    stages[size_t(use.access) * usage_count + size_t(use.usage)] |=
                        uint8_t(1u << size_t(use.stage));
                }
                bool Allows(RenderGraphAccess access, RenderGraphUsage usage, RenderGraphStage stage) const
                {
                    const auto mask = stage == RenderGraphStage::None ? uint8_t{255} : uint8_t(1u << size_t(stage));
                    const auto base = size_t(access) * usage_count;
                    if (usage != RenderGraphUsage::Undefined) return (stages[base + size_t(usage)] & mask) != 0;
                    for (size_t i = 0; i < usage_count; ++i)
                        if (stages[base + i] & mask) return true;
                    return false;
                }
            };
            std::unordered_map<graphics::BufferHandle, GroupPermissions> buffer_permissions_;
            std::unordered_map<graphics::AccelerationStructureHandle, GroupPermissions> structure_permissions_;
            const CompiledRenderGraph::Pass &pass_;
            const RenderGraphBindings &bindings_;
            graphics::CommandRecorder &recorder_;
            std::unordered_map<graphics::TextureHandle, uint8_t> texture_permissions_;
            std::unordered_set<graphics::DescriptorSetHandle> validated_bindings_;
            bool failed_ = false;
        };
    }

    bool RenderGraphPassContext::Declares(
        const RenderFrameGraphResourceHandle &handle, RenderGraphAccess access) const noexcept
    {
        return std::any_of(pass_.uses.begin(), pass_.uses.end(), [&handle, access](const auto &use) {
            return use.handle == handle && use.access == access;
        });
    }

    RenderTarget *RenderGraphPassContext::ResolveTexture(
        RenderFrameResourceRole role, RenderGraphAccess access) const
    {
        if (!aliases_.empty())
        {
            for (const auto &alias : aliases_)
                if (alias.role == role && alias.access == access)
                    if (const auto *handle = std::get_if<GraphTextureHandle >(&alias.handle))
                        return ResolveTexture(*handle, access);
            *violation_sink_ = "Native adapter requested an unbound port";
            return {};
        }
        for (const RenderGraphPhysicalResource &resource : bindings_.Resources())
        {
            if (resource.role != role)
                continue;
            if (!Declares(resource.logical, access))
                continue;
            if (const auto *target = std::get_if<RenderTarget *>(&resource.physical))
                return *target;
        }
        *violation_sink_ = "Pass requested texture role " +
            std::to_string(static_cast<unsigned>(role)) + " with access " +
            std::to_string(static_cast<unsigned>(access)) +
            " that is not declared or physically bound";
        return nullptr;
    }

    std::span<const graphics::BufferHandle> RenderGraphPassContext::ResolveBuffers(
        RenderFrameResourceRole role, RenderGraphAccess access) const
    {
        if (!aliases_.empty())
        {
            for (const auto &alias : aliases_)
                if (alias.role == role && alias.access == access)
                    if (const auto *handle = std::get_if<GraphBufferHandle >(&alias.handle))
                        return ResolveBuffers(*handle, access);
            *violation_sink_ = "Native adapter requested an unbound port";
            return {};
        }
        for (const RenderGraphPhysicalResource &resource : bindings_.Resources())
        {
            if (resource.role != role)
                continue;
            if (!Declares(resource.logical, access))
                continue;
            if (const auto *buffers =
                    std::get_if<std::vector<graphics::BufferHandle>>(&resource.physical))
                return *buffers;
        }
        *violation_sink_ = "Pass requested buffer role " +
            std::to_string(static_cast<unsigned>(role)) + " with access " +
            std::to_string(static_cast<unsigned>(access)) +
            " that is not declared or physically bound";
        return {};
    }

    std::span<const graphics::AccelerationStructureHandle>
    RenderGraphPassContext::ResolveAccelerationStructures(
        RenderFrameResourceRole role, RenderGraphAccess access) const
    {
        if (!aliases_.empty())
        {
            for (const auto &alias : aliases_)
                if (alias.role == role && alias.access == access)
                    if (const auto *handle = std::get_if<GraphAccelerationStructureHandle >(&alias.handle))
                        return ResolveAccelerationStructures(*handle, access);
            *violation_sink_ = "Native adapter requested an unbound port";
            return {};
        }
        for (const RenderGraphPhysicalResource &resource : bindings_.Resources())
        {
            if (resource.role != role)
                continue;
            if (!Declares(resource.logical, access))
                continue;
            if (const auto *structures = std::get_if<
                    std::vector<graphics::AccelerationStructureHandle>>(&resource.physical))
                return *structures;
        }
        *violation_sink_ = "Pass requested acceleration-structure role " +
            std::to_string(static_cast<unsigned>(role)) + " with access " +
            std::to_string(static_cast<unsigned>(access)) +
            " that is not declared or physically bound";
        return {};
    }

    RenderTarget *RenderGraphPassContext::ResolveTexture(
        GraphTextureHandle handle, RenderGraphAccess access) const
    {
        if (Declares(handle, access))
            return bindings_.ResolveTexture(handle);
        *violation_sink_ = "Pass requested an undeclared texture handle or access intent";
        return nullptr;
    }

    std::span<const graphics::BufferHandle> RenderGraphPassContext::ResolveBuffers(
        GraphBufferHandle handle, RenderGraphAccess access) const
    {
        if (Declares(handle, access))
            return bindings_.ResolveBuffers(handle);
        *violation_sink_ = "Pass requested an undeclared buffer handle or access intent";
        return {};
    }

    std::span<const graphics::AccelerationStructureHandle>
    RenderGraphPassContext::ResolveAccelerationStructures(
        GraphAccelerationStructureHandle handle, RenderGraphAccess access) const
    {
        if (Declares(handle, access))
            return bindings_.ResolveAccelerationStructures(handle);
        *violation_sink_ = "Pass requested an undeclared acceleration-structure handle or access intent";
        return {};
    }

    bool RenderGraphPassContext::RecordMetric(std::string_view id, double value) const
    {
        if (!observation_ || !definition_) return false;
        const auto found = std::find_if(definition_->metrics.begin(), definition_->metrics.end(),
            [&](const auto &metric) { return metric.id == id; });
        if (found == definition_->metrics.end() || !std::isfinite(value))
        { observation_->diagnostic = "invalid_custom_metric:" + std::string(id); return false; }
        auto entry = std::find_if(observation_->metrics.begin(), observation_->metrics.end(),
                                 [&](const auto &metric) { return metric.id == id; });
        if (entry == observation_->metrics.end()) observation_->metrics.push_back({std::string(id), value});
        else if (!entry->value) entry->value = value;
        else switch (found->aggregation)
        {
        case GraphMetricAggregation::Sum: *entry->value += value; break;
        case GraphMetricAggregation::Latest: entry->value = value; break;
        case GraphMetricAggregation::Minimum: *entry->value = std::min(*entry->value, value); break;
        case GraphMetricAggregation::Maximum: *entry->value = std::max(*entry->value, value); break;
        }
        return true;
    }

    void RenderGraphExecutor::FailObservation(std::string stage, std::string diagnostic)
    {
        observation_.frame_succeeded = false;
        observation_.failure_stage = std::move(stage);
        observation_.diagnostic = std::move(diagnostic);
        observation_.gpu_complete = true;
        observation_.gpu_coverage = "not_recorded";
        for (auto &pass : observation_.passes) pass.gpu_availability = "not_recorded";
    }

    bool RenderGraphExecutor::BeginFrame(const CompiledRenderGraph &plan, uint64_t cpu_frame)
    {
        Abort();
        frame_.emplace(plan);
        plan_ = &plan;
        const auto observation_started = ObservationClock::now();
        observation_ = {};
        observation_.catalog = plan.ObservationCatalog();
        observation_.cpu_frame = cpu_frame;
        observation_.passes.resize(observation_.catalog->passes.size());
        for (size_t i = 0; i < observation_.passes.size(); ++i)
        {
            observation_.passes[i].token = observation_.catalog->passes[i].token;
            observation_.passes[i].gpu_availability = "not_executed";
        }
        observation_.observation_cpu_ms = ElapsedMs(observation_started);
        return true;
    }

    bool RenderGraphExecutor::BeginFrame(const CompiledRenderGraph &plan,
                                         const RenderGraphBindings &bindings,
                                         graphics::CommandRecorder &recorder,
                                         graphics::RenderBackend *backend, uint64_t cpu_frame)
    {
        std::string error;
        if (!bindings.Validate(plan, error))
        {
            if (!frame_ || plan_ != &plan) BeginFrame(plan, cpu_frame);
            diagnostic_ = std::move(error);
            FailObservation("binding_validation", diagnostic_);
            Abort();
            return false;
        }
        if (!frame_.has_value() || plan_ != &plan)
            BeginFrame(plan);
        const auto observation_started = ObservationClock::now();
        bindings_ = &bindings;
        recorder_ = &recorder;
        observation_backend_ = backend;
        observation_.cpu_frame = cpu_frame;
        const auto &ids = observation_.catalog->execution_order;
        observation_.gpu_coverage = ids.size() > graphics::kMaxGpuProfilePasses ? "capacity_exceeded" :
            backend ? graphics::GpuProfilePreparationName(backend->PrepareGpuProfileFrame(cpu_frame, plan.GraphId(), ids)) : "unsupported";
        std::unordered_map<graphics::RenderTargetHandle, uint32_t> groups;
        std::unordered_map<graphics::RenderTargetHandle, TextureFootprint> footprints;
        observation_.unique_estimated_bytes = 0;
        observation_.unique_allocation_bytes = 0;
        for (const auto &logical : observation_.catalog->resources)
        {
            GraphResourceObservation resource; resource.id = logical.id;
            for (const auto &binding : bindings.Resources())
                if (binding.logical.index() == logical.kind &&
                    std::visit([](auto h) { return h.resource; }, binding.logical) == logical.resource)
                {
                    resource.bound = true;
                    if (const auto *target = std::get_if<RenderTarget *>(&binding.physical); target && *target)
                    {
                        auto [entry, inserted] = groups.try_emplace((*target)->GetHandle(), static_cast<uint32_t>(groups.size() + 1));
                        resource.physical_group = entry->second;
                        if (inserted)
                        {
                            auto footprint = (*target)->GetFootprint();
                            footprints.emplace((*target)->GetHandle(), footprint);
                            if (observation_.unique_estimated_bytes) *observation_.unique_estimated_bytes += footprint.payload_bytes;
                            if (footprint.allocation_bytes && observation_.unique_allocation_bytes)
                                *observation_.unique_allocation_bytes += *footprint.allocation_bytes;
                            else observation_.unique_allocation_bytes.reset();
                        }
                        resource.estimated_bytes = footprints.at((*target)->GetHandle()).payload_bytes;
                        resource.allocation_bytes = footprints.at((*target)->GetHandle()).allocation_bytes;
                        resource.width = (*target)->GetWidth(); resource.height = (*target)->GetHeight();
                    }
                    else
                    {
                        observation_.unique_estimated_bytes.reset();
                        observation_.unique_allocation_bytes.reset();
                    }
                    break;
                }
            observation_.resources.push_back(std::move(resource));
        }
        observation_.observation_cpu_ms += ElapsedMs(observation_started);
        return true;
    }

    bool RenderGraphExecutor::AcquireTransients(
        const CompiledRenderGraph &plan, graphics::RenderBackend &backend,
        graphics::Extent2D extent,
        const std::function<std::optional<graphics::RenderTargetDesc>(
            uint64_t, graphics::Extent2D)> &describe,
        std::string &error)
    {
        ReleaseTransients();
        transient_backend_ = &backend;
        for (const CompiledRenderGraph::TransientResource &transient : plan.Transients())
        {
            const auto desc = describe ? describe(transient.key, extent) : std::nullopt;
            if (!desc.has_value())
            {
                error = "No description exists for a declared transient resource";
                ReleaseTransients();
                return false;
            }
            const graphics::RenderTargetHandle handle = backend.AcquireTransientRenderTarget(*desc);
            if (!handle.IsValid())
            {
                error = "Graphics could not acquire a declared transient resource";
                ReleaseTransients();
                return false;
            }
            TransientLease lease{};
            lease.key = transient.key;
            lease.handle = handle;
            lease.target = std::make_unique<RenderTarget>();
            lease.target->Adopt(backend, handle, *desc);
            if (!lease.target->IsValid())
            {
                backend.ReleaseTransientRenderTarget(handle);
                error = "A transient render target wrapper could not adopt its pool handle";
                ReleaseTransients();
                return false;
            }
            transient_leases_.push_back(std::move(lease));
        }
        return true;
    }

    RenderTarget *RenderGraphExecutor::ResolveTransient(uint64_t key) const noexcept
    {
        const auto it = std::find_if(transient_leases_.begin(), transient_leases_.end(),
                                     [key](const auto &lease) { return lease.key == key; });
        return it != transient_leases_.end() ? it->target.get() : nullptr;
    }

    bool RenderGraphExecutor::ExecuteRenderer(
        const std::function<bool(const CompiledRenderGraph::Pass &)> &record_pass)
    {
        return bindings_ == nullptr && recorder_ == nullptr && frame_.has_value() &&
            frame_->ExecuteRenderer([&](const auto &pass) {
                auto &sample = observation_.passes[pass.id.index];
                PassObservationScope scope(sample, nullptr, observation_.observation_cpu_ms);
                return record_pass(pass);
            });
    }

    bool RenderGraphExecutor::ExecuteRenderer(
        const std::function<RenderGraphPassDisposition(
            const CompiledRenderGraph::Pass &)> &disposition,
        const std::function<bool(const RenderGraphPassContext &)> &record_pass,
        const std::function<void(uint64_t)> &begin_profile,
        const std::function<void(uint64_t)> &end_profile)
    {
        if (!frame_.has_value() || plan_ == nullptr || bindings_ == nullptr || recorder_ == nullptr)
            return false;
        return frame_->ExecuteRenderer([&](const CompiledRenderGraph::Pass &pass) {
            auto &sample = observation_.passes[pass.id.index];
            PassObservationScope scope(sample, recorder_, observation_.observation_cpu_ms);
            auto phase = ObservationClock::now();
            const RenderGraphPassDisposition pass_disposition = disposition
                ? disposition(pass)
                : RenderGraphPassDisposition::Record;
            sample.cpu_prepare_ms = ElapsedMs(phase);
            if (pass_disposition == RenderGraphPassDisposition::Fail)
            { sample.diagnostic = "disposition_rejected"; return false; }
            if (pass_disposition == RenderGraphPassDisposition::ReusePreviousOutput)
                return frame_->MarkReused(pass.id);
            phase = ObservationClock::now();
            std::string error;
            if (!bindings_->ApplyPassTransitions(*plan_, pass, *recorder_, error))
            {
                sample.cpu_transition_ms = ElapsedMs(phase);
                sample.diagnostic = "transition_failed:" + error;
                if (diagnostic_.empty())
                    diagnostic_ = "Pass '" + pass.name + "' transition failed: " + error;
                return false;
            }
            sample.cpu_transition_ms = ElapsedMs(phase);
            phase = ObservationClock::now();
            RenderTarget *attachment = bindings_->ResolveWriteAttachment(pass);
            const bool has_attachment_write = std::any_of(
                pass.uses.begin(), pass.uses.end(), [](const RenderGraphResourceUse &use) {
                    return use.access == RenderGraphAccess::Write &&
                           std::holds_alternative<GraphTextureHandle>(use.handle) &&
                           (use.usage == RenderGraphUsage::ColorAttachment ||
                            use.usage == RenderGraphUsage::DepthAttachment);
                });
            if (has_attachment_write && attachment == nullptr)
            { sample.cpu_attachment_ms = ElapsedMs(phase); sample.diagnostic = "attachment_unavailable"; return false; }

            std::optional<graphics::RenderTargetLoadOp> color_load;
            for (const RenderGraphResourceUse &use : pass.uses)
            {
                if (use.usage == RenderGraphUsage::ColorAttachment &&
                    use.attachment_op != RenderGraphAttachmentOp::None)
                {
                    if (attachment->GetColorAttachmentCount() == 0 || color_load)
                        return false;
                    color_load = use.attachment_op == RenderGraphAttachmentOp::Load
                        ? graphics::RenderTargetLoadOp::Load : graphics::RenderTargetLoadOp::Clear;
                }
            }

            const uint64_t profile_key = pass.user_key.value_or(0);
            if (begin_profile)
                begin_profile(profile_key);
            if (observation_backend_ && observation_.gpu_coverage == "pending")
            {
                sample.gpu_availability = "pending";
                observation_backend_->BeginGpuProfilePass(pass.id.index + 1);
            }
            bool attachment_open = false;
            bool succeeded = true;
            if (attachment != nullptr)
            {
                attachment_open = attachment->BeginRecording(*recorder_, color_load);
                succeeded = attachment_open;
            }
            sample.cpu_attachment_ms = ElapsedMs(phase);
            phase = ObservationClock::now();
            if (succeeded)
            {
                GraphPassRecorder recorder(pass, *bindings_, *recorder_);
                const RenderGraphPassContext context(pass, *bindings_, recorder, &sample,
                    &observation_.catalog->passes[pass.id.index]);
                try
                {
                    succeeded = record_pass(context);
                }
                catch (const std::exception &error)
                {
                    if (diagnostic_.empty()) diagnostic_ = "Pass '" + pass.name + "' threw: " + error.what();
                    succeeded = false;
                }
                catch (...)
                {
                    if (diagnostic_.empty()) diagnostic_ = "Pass '" + pass.name + "' threw an unknown exception";
                    succeeded = false;
                }
                if (recorder.HasRecordingFailure())
                {
                    if (diagnostic_.empty())
                        diagnostic_ = "Pass '" + pass.name + "' rejected a command or undeclared binding";
                    succeeded = false;
                }
                if (!context.IsClean())
                {
                    if (diagnostic_.empty())
                        diagnostic_ = "Pass '" + pass.name + "' (key " +
                            std::to_string(profile_key) + ") violated graph bindings: " +
                            context.GetViolation();
                    succeeded = false;
                }
            }
            sample.cpu_record_ms = ElapsedMs(phase);
            phase = ObservationClock::now();
            if (attachment_open)
                attachment->EndRecording(*recorder_);
            if (end_profile) end_profile(profile_key);
            if (observation_backend_ && observation_.gpu_coverage == "pending")
                observation_backend_->EndGpuProfilePass(pass.id.index + 1);
            sample.cpu_teardown_ms = ElapsedMs(phase);
            if (!succeeded) sample.diagnostic = diagnostic_.empty() ? "recording_rejected" : diagnostic_;
            return succeeded;
        });
    }

    bool RenderGraphExecutor::CanExecuteExternal() const noexcept
    {
        return frame_.has_value() && frame_->CanExecuteExternal();
    }

    bool RenderGraphExecutor::ExecuteExternal(
        const std::function<void()> &record_pass)
    {
        return bindings_ == nullptr && recorder_ == nullptr && frame_.has_value() &&
            frame_->ExecuteExternal([&]() {
                const auto terminal = std::find_if(plan_->Passes().begin(), plan_->Passes().end(),
                    [](const auto &pass) { return pass.owner == RenderGraphPassOwner::External && pass.terminal; });
                if (terminal == plan_->Passes().end()) return false;
                auto &sample = observation_.passes[terminal->id.index];
                PassObservationScope scope(sample, nullptr, observation_.observation_cpu_ms);
                record_pass();
                return true;
            });
    }

    bool RenderGraphExecutor::ExecuteExternal(
        const std::function<void()> &record_pass,
        const std::function<void()> &begin_profile,
        const std::function<void()> &end_profile)
    {
        if (!frame_.has_value() || plan_ == nullptr || bindings_ == nullptr || recorder_ == nullptr)
        {
            if (diagnostic_.empty())
                diagnostic_ = "External terminal has no active frame binding context";
            return false;
        }
        bool callback_failed = false;
        const bool executed = frame_->ExecuteExternal([&]() -> bool {
            const auto terminal = std::find_if(
                plan_->Passes().begin(), plan_->Passes().end(), [](const auto &pass) {
                    return pass.owner == RenderGraphPassOwner::External && pass.terminal;
                });
            if (terminal == plan_->Passes().end())
            {
                external_transition_failed_ = true;
                if (diagnostic_.empty())
                    diagnostic_ = "Compiled plan has no external terminal pass";
                callback_failed = true;
                return false;
            }
            auto &sample = observation_.passes[terminal->id.index];
            PassObservationScope scope(sample, recorder_, observation_.observation_cpu_ms);
            auto phase = ObservationClock::now();
            std::string error;
            if (!bindings_->ApplyPassTransitions(*plan_, *terminal, *recorder_, error))
            {
                external_transition_failed_ = true;
                if (diagnostic_.empty())
                    diagnostic_ = "External terminal transition failed: " + error;
                callback_failed = true;
                return false;
            }
            sample.cpu_transition_ms = ElapsedMs(phase);
            phase = ObservationClock::now();
            if (observation_backend_ && observation_.gpu_coverage == "pending")
            { sample.gpu_availability = "pending"; observation_backend_->BeginGpuProfilePass(terminal->id.index + 1); }
            if (begin_profile) begin_profile();
            bool succeeded = true;
            try
            {
                record_pass();
            }
            catch (const std::exception &error)
            {
                if (diagnostic_.empty()) diagnostic_ = "External terminal threw: " + std::string(error.what());
                succeeded = false;
            }
            catch (...)
            {
                if (diagnostic_.empty()) diagnostic_ = "External terminal threw an unknown exception";
                succeeded = false;
            }
            if (end_profile) end_profile();
            if (observation_backend_ && observation_.gpu_coverage == "pending")
                observation_backend_->EndGpuProfilePass(terminal->id.index + 1);
            sample.cpu_record_ms = ElapsedMs(phase);
            if (!succeeded) sample.diagnostic = diagnostic_.empty() ? "recording_rejected" : diagnostic_;
            return succeeded;
        });
        if (callback_failed)
            external_transition_failed_ = true;
        return executed;
    }

    RenderGraphExecutionResult RenderGraphExecutor::Finalize()
    {
        RenderGraphExecutionResult result{};
        if (!frame_.has_value())
        {
            result.diagnostic = "No render graph frame is active";
            return result;
        }
        result.finalized = frame_->Finalize(result.diagnostic);
        if (result.diagnostic.empty())
            result.diagnostic = diagnostic_;
        result.required_pass_failed = frame_->HasRequiredFailure();
        result.frame_succeeded = result.finalized && !result.required_pass_failed &&
                                  !external_transition_failed_;
        if (plan_ != nullptr)
        {
            result.pass_outcomes.reserve(plan_->Passes().size());
            for (std::size_t index = 0; index < plan_->Passes().size(); ++index)
            {
                const auto &pass = plan_->Passes()[index];
                result.pass_outcomes.emplace_back(
                    pass.user_key.value_or(static_cast<uint64_t>(index)),
                    frame_->GetOutcome(pass.id));
            }
        }
        observation_.frame_succeeded = result.frame_succeeded;
        if (!result.frame_succeeded && observation_.failure_stage.empty())
            observation_.failure_stage = external_transition_failed_ ? "external_transition" :
                result.required_pass_failed ? "recording" : "execution_incomplete";
        observation_.diagnostic = result.diagnostic;
        observation_.cpu_scope_sum_ms = 0.0;
        for (const auto &pass : plan_->Passes())
        {
            auto &sample = observation_.passes[pass.id.index];
            sample.outcome = frame_->GetOutcome(pass.id);
            if (sample.cpu_time_ms) *observation_.cpu_scope_sum_ms += *sample.cpu_time_ms;
            if (sample.gpu_availability == "not_executed" && sample.outcome == RenderGraphPassOutcome::Executed)
                sample.gpu_availability = observation_.gpu_coverage;
        }
        return result;
    }

    bool RenderGraphExecutor::Finalize(std::string &error)
    {
        RenderGraphExecutionResult result = Finalize();
        error = std::move(result.diagnostic);
        return result.finalized;
    }

    bool RenderGraphExecutor::HasRequiredFailure() const noexcept
    {
        return frame_.has_value() && frame_->HasRequiredFailure();
    }

    RenderGraphPassOutcome RenderGraphExecutor::GetOutcome(uint64_t pass_key) const noexcept
    {
        return frame_.has_value() ? frame_->GetOutcome(pass_key)
                                  : RenderGraphPassOutcome::NotInPlan;
    }

    void RenderGraphExecutor::Abort() noexcept
    {
        frame_.reset();
        plan_ = nullptr;
        bindings_ = nullptr;
        recorder_ = nullptr;
        observation_backend_ = nullptr;
        external_transition_failed_ = false;
        diagnostic_.clear();
        ReleaseTransients();
    }

    void RenderGraphExecutor::ReleaseTransients() noexcept
    {
        for (TransientLease &lease : transient_leases_)
        {
            if (lease.target)
                lease.target->Cleanup();
            if (transient_backend_ != nullptr && lease.handle.IsValid())
                transient_backend_->ReleaseTransientRenderTarget(lease.handle);
        }
        transient_leases_.clear();
        transient_backend_ = nullptr;
    }
}
