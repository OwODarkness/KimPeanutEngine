#include "render_graph_executor.h"

#include <algorithm>
#include <exception>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

namespace kpengine::render
{
    namespace
    {
        class GraphPassRecorder final : public graphics::CommandRecorder
        {
        public:
            GraphPassRecorder(const CompiledRenderGraph::Pass &pass,
                              const RenderGraphBindings &bindings, graphics::CommandRecorder &recorder)
                : pass_(pass), bindings_(bindings), recorder_(recorder)
            {
                for (const auto &resource : bindings_.Resources())
                {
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
            void BindMesh(graphics::MeshHandle mesh) override
            {
                if (!pass_.retained_external_reads) { Reject(); return; }
                recorder_.BindMesh(mesh);
                Accept(!recorder_.HasRecordingFailure());
            }
            bool BindGeometry(const graphics::GeometryView &geometry) override
            {
                for (const auto &vertex : geometry.vertices)
                    if (!AllowsGroup(vertex.buffer, RenderGraphAccess::Read)) return Reject();
                if (!AllowsGroup(geometry.indices.buffer, RenderGraphAccess::Read)) return Reject();
                return Accept(recorder_.BindGeometry(geometry));
            }
            bool BindResourceBindings(graphics::PipelineHandle pipeline,
                                       graphics::DescriptorSetHandle handle,
                                       const graphics::DynamicUniformOffsets &offsets) override
            {
                if (!validated_bindings_.contains(handle))
                {
                    const auto *description = recorder_.GetResourceBindings(handle);
                    if (!description || !Validate(description->bindings)) return Reject();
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
            graphics::CommandRecorderProfileCounters GetProfileCounters() const override
            {
                return recorder_.GetProfileCounters();
            }
            bool HasRecordingFailure() const noexcept override { return failed_; }

        private:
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
                             RenderGraphUsage usage = RenderGraphUsage::Undefined) const
            {
                bool graph_owned = false;
                for (const auto &resource : bindings_.Resources())
                {
                    const auto *group = std::get_if<std::vector<Handle>>(&resource.physical);
                    if (!group || std::find(group->begin(), group->end(), handle) == group->end()) continue;
                    graph_owned = true;
                    if (std::any_of(pass_.uses.begin(), pass_.uses.end(), [&](const auto &use) {
                        return use.handle == resource.logical && use.access == access &&
                            (usage == RenderGraphUsage::Undefined || use.usage == usage);
                    })) return true;
                }
                return !graph_owned && pass_.retained_external_reads && access == RenderGraphAccess::Read &&
                    (usage == RenderGraphUsage::Undefined || usage == RenderGraphUsage::StorageRead);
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
        for (const RenderGraphPhysicalResource &resource : bindings_.Resources())
        {
            if (resource.role != role)
                continue;
            if (!Declares(resource.logical, access))
                continue;
            if (const auto *target = std::get_if<RenderTarget *>(&resource.physical))
                return *target;
        }
        violation_ = "Pass requested texture role " +
            std::to_string(static_cast<unsigned>(role)) + " with access " +
            std::to_string(static_cast<unsigned>(access)) +
            " that is not declared or physically bound";
        return nullptr;
    }

    std::span<const graphics::BufferHandle> RenderGraphPassContext::ResolveBuffers(
        RenderFrameResourceRole role, RenderGraphAccess access) const
    {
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
        violation_ = "Pass requested buffer role " +
            std::to_string(static_cast<unsigned>(role)) + " with access " +
            std::to_string(static_cast<unsigned>(access)) +
            " that is not declared or physically bound";
        return {};
    }

    std::span<const graphics::AccelerationStructureHandle>
    RenderGraphPassContext::ResolveAccelerationStructures(
        RenderFrameResourceRole role, RenderGraphAccess access) const
    {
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
        violation_ = "Pass requested acceleration-structure role " +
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
        violation_ = "Pass requested an undeclared texture handle or access intent";
        return nullptr;
    }

    std::span<const graphics::BufferHandle> RenderGraphPassContext::ResolveBuffers(
        GraphBufferHandle handle, RenderGraphAccess access) const
    {
        if (Declares(handle, access))
            return bindings_.ResolveBuffers(handle);
        violation_ = "Pass requested an undeclared buffer handle or access intent";
        return {};
    }

    std::span<const graphics::AccelerationStructureHandle>
    RenderGraphPassContext::ResolveAccelerationStructures(
        GraphAccelerationStructureHandle handle, RenderGraphAccess access) const
    {
        if (Declares(handle, access))
            return bindings_.ResolveAccelerationStructures(handle);
        violation_ = "Pass requested an undeclared acceleration-structure handle or access intent";
        return {};
    }

    bool RenderGraphExecutor::BeginFrame(const CompiledRenderGraph &plan)
    {
        Abort();
        frame_.emplace(plan);
        plan_ = &plan;
        return true;
    }

    bool RenderGraphExecutor::BeginFrame(const CompiledRenderGraph &plan,
                                         const RenderGraphBindings &bindings,
                                         graphics::CommandRecorder &recorder)
    {
        std::string error;
        if (!bindings.Validate(plan, error))
        {
            Abort();
            diagnostic_ = std::move(error);
            return false;
        }
        if (!frame_.has_value() || plan_ != &plan)
            BeginFrame(plan);
        bindings_ = &bindings;
        recorder_ = &recorder;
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
            frame_->ExecuteRenderer(record_pass);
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
            const RenderGraphPassDisposition pass_disposition = disposition
                ? disposition(pass)
                : RenderGraphPassDisposition::Record;
            if (pass_disposition == RenderGraphPassDisposition::Fail)
                return false;
            if (pass_disposition == RenderGraphPassDisposition::ReusePreviousOutput)
                return frame_->MarkReused(pass.id);
            std::string error;
            if (!bindings_->ApplyPassTransitions(*plan_, pass, *recorder_, error))
            {
                if (diagnostic_.empty())
                    diagnostic_ = "Pass '" + pass.name + "' transition failed: " + error;
                return false;
            }
            RenderTarget *attachment = bindings_->ResolveWriteAttachment(pass);
            const bool has_attachment_write = std::any_of(
                pass.uses.begin(), pass.uses.end(), [](const RenderGraphResourceUse &use) {
                    return use.access == RenderGraphAccess::Write &&
                           std::holds_alternative<GraphTextureHandle>(use.handle) &&
                           (use.usage == RenderGraphUsage::ColorAttachment ||
                            use.usage == RenderGraphUsage::DepthAttachment);
                });
            if (has_attachment_write && attachment == nullptr)
                return false;

            std::optional<graphics::RenderTargetLoadOp> color_load;
            for (const RenderGraphResourceUse &use : pass.uses)
            {
                if (use.usage == RenderGraphUsage::ColorAttachment &&
                    use.attachment_op != RenderGraphAttachmentOp::None)
                {
                    if (attachment->GetColorAttachmentCount() != 1 || color_load)
                        return false;
                    color_load = use.attachment_op == RenderGraphAttachmentOp::Load
                        ? graphics::RenderTargetLoadOp::Load : graphics::RenderTargetLoadOp::Clear;
                }
            }

            const uint64_t profile_key = pass.user_key.value_or(0);
            if (begin_profile)
                begin_profile(profile_key);
            bool attachment_open = false;
            bool succeeded = true;
            if (attachment != nullptr)
            {
                attachment_open = attachment->BeginRecording(*recorder_, color_load);
                succeeded = attachment_open;
            }
            if (succeeded)
            {
                GraphPassRecorder recorder(pass, *bindings_, *recorder_);
                const RenderGraphPassContext context(pass, *bindings_, recorder);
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
            if (attachment_open)
                attachment->EndRecording(*recorder_);
            if (end_profile)
                end_profile(profile_key);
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
            frame_->ExecuteExternal([&record_pass]() {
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
            std::string error;
            if (!bindings_->ApplyPassTransitions(*plan_, *terminal, *recorder_, error))
            {
                external_transition_failed_ = true;
                if (diagnostic_.empty())
                    diagnostic_ = "External terminal transition failed: " + error;
                callback_failed = true;
                return false;
            }
            if (begin_profile)
                begin_profile();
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
            if (end_profile)
                end_profile();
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
