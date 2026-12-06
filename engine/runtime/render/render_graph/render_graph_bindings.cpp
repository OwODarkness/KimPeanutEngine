#include "render_graph_bindings.h"

#include <algorithm>
#include <type_traits>

namespace kpengine::render
{
    namespace
    {
        graphics::ResourceUsage ToResourceUsage(RenderGraphUsage usage)
        {
            switch (usage)
            {
            case RenderGraphUsage::Sampled: return graphics::ResourceUsage::Sampled;
            case RenderGraphUsage::ColorAttachment: return graphics::ResourceUsage::ColorAttachment;
            case RenderGraphUsage::DepthAttachment: return graphics::ResourceUsage::DepthAttachment;
            case RenderGraphUsage::TransferSource: return graphics::ResourceUsage::TransferSource;
            case RenderGraphUsage::TransferDestination: return graphics::ResourceUsage::TransferDestination;
            case RenderGraphUsage::AccelerationStructureBuildInput:
                return graphics::ResourceUsage::AccelerationStructureBuildInput;
            case RenderGraphUsage::AccelerationStructureBuildOutput:
                return graphics::ResourceUsage::AccelerationStructureBuildOutput;
            case RenderGraphUsage::AccelerationStructureRead:
                return graphics::ResourceUsage::AccelerationStructureRead;
            case RenderGraphUsage::StorageRead: return graphics::ResourceUsage::StorageRead;
            case RenderGraphUsage::StorageWrite: return graphics::ResourceUsage::StorageWrite;
            case RenderGraphUsage::IndirectArguments: return graphics::ResourceUsage::IndirectArguments;
            case RenderGraphUsage::VertexInput: return graphics::ResourceUsage::VertexInput;
            case RenderGraphUsage::IndexInput: return graphics::ResourceUsage::IndexInput;
            case RenderGraphUsage::Present: return graphics::ResourceUsage::Present;
            case RenderGraphUsage::Undefined: break;
            }
            return graphics::ResourceUsage::Undefined;
        }

        graphics::RenderTargetAttachmentScope ToAttachmentScope(
            RenderGraphAttachmentScope scope)
        {
            return scope.all ? graphics::RenderTargetAttachmentScope{}
                             : graphics::RenderTargetAttachmentScope{
                                   false, scope.color_mask, scope.depth};
        }

        graphics::ResourcePipelineStage ToPipelineStage(RenderGraphStage stage)
        {
            switch (stage)
            {
            case RenderGraphStage::None: return graphics::ResourcePipelineStage::Automatic;
            case RenderGraphStage::FragmentShader: return graphics::ResourcePipelineStage::FragmentShader;
            case RenderGraphStage::ComputeShader: return graphics::ResourcePipelineStage::ComputeShader;
            case RenderGraphStage::RayTracingShader: return graphics::ResourcePipelineStage::RayTracingShader;
            case RenderGraphStage::Transfer: return graphics::ResourcePipelineStage::Transfer;
            case RenderGraphStage::VertexShader: return graphics::ResourcePipelineStage::VertexShader;
            case RenderGraphStage::DrawIndirect: return graphics::ResourcePipelineStage::DrawIndirect;
            case RenderGraphStage::VertexInput: return graphics::ResourcePipelineStage::VertexInput;
            }
            return graphics::ResourcePipelineStage::Automatic;
        }

        template <typename T>
        bool Contains(std::span<const T> values, const T &value)
        {
            return std::find(values.begin(), values.end(), value) != values.end();
        }

        bool IsNonEmpty(const RenderGraphPhysicalResource &resource)
        {
            return std::visit(
                [](const auto &physical) {
                    using T = std::decay_t<decltype(physical)>;
                    if constexpr (std::is_same_v<T, RenderTarget *>)
                    {
                        return physical != nullptr;
                    }
                    else
                    {
                        return !physical.empty() &&
                               std::all_of(physical.begin(), physical.end(),
                                           [](const auto handle) { return handle.IsValid(); });
                    }
                },
                resource.physical);
        }
    }

    bool RenderGraphBindings::Add(RenderGraphPhysicalResource resource, std::string &error)
    {
        const auto existing = std::find_if(resources_.begin(), resources_.end(),
                                            [&resource](const auto &entry) {
                                                return entry.logical == resource.logical;
                                            });
        if (existing != resources_.end())
        {
            error = "A graph handle was bound more than once";
            return false;
        }
        if (!IsNonEmpty(resource))
        {
            error = "A required graph binding is empty or contains an invalid handle";
            return false;
        }
        resources_.push_back(std::move(resource));
        validated_graph_id_.reset();
        return true;
    }

    bool RenderGraphBindings::AddTexture(RenderFrameGraphResourceHandle logical,
                                         RenderFrameResourceRole role, RenderTarget *target,
                                         std::string &error)
    {
        if (!std::holds_alternative<GraphTextureHandle>(logical))
        {
            error = "Texture binding received a non-texture graph handle";
            return false;
        }
        if (target == nullptr || !target->IsValid())
        {
            error = "Texture binding requires a live target";
            return false;
        }
        RenderGraphPhysicalResource resource{std::move(logical), role, target};
        resource.texture_description = target->GetDescription();
        resource.target_handle = target->GetHandle();
        for (uint32_t index = 0; index < target->GetColorAttachmentCount(); ++index)
            resource.color_textures.push_back(target->GetColorAttachmentTexture(index));
        resource.sampled_depth = target->GetSampledDepthTexture();
        return Add(std::move(resource), error);
    }

    bool RenderGraphBindings::AddBuffers(RenderFrameGraphResourceHandle logical,
                                         RenderFrameResourceRole role,
                                         std::span<const graphics::BufferHandle> buffers,
                                         std::string &error)
    {
        if (!std::holds_alternative<GraphBufferHandle>(logical))
        {
            error = "Buffer binding received a non-buffer graph handle";
            return false;
        }
        std::vector<graphics::BufferHandle> unique;
        unique.reserve(buffers.size());
        for (const graphics::BufferHandle buffer : buffers)
        {
            if (!Contains<graphics::BufferHandle>(unique, buffer))
            {
                unique.push_back(buffer);
            }
        }
        return Add({std::move(logical), role, std::move(unique)}, error);
    }

    bool RenderGraphBindings::AddAccelerationStructures(
        RenderFrameGraphResourceHandle logical, RenderFrameResourceRole role,
        std::span<const graphics::AccelerationStructureHandle> structures, std::string &error)
    {
        if (!std::holds_alternative<GraphAccelerationStructureHandle>(logical))
        {
            error = "Acceleration structure binding received a different graph handle kind";
            return false;
        }
        std::vector<graphics::AccelerationStructureHandle> unique;
        unique.reserve(structures.size());
        for (const graphics::AccelerationStructureHandle structure : structures)
        {
            if (!Contains<graphics::AccelerationStructureHandle>(unique, structure))
            {
                unique.push_back(structure);
            }
        }
        return Add({std::move(logical), role, std::move(unique)}, error);
    }

    bool RenderGraphBindings::Validate(const CompiledRenderFramePlan &plan,
                                       std::string &error) const
    {
        for (const RenderFrameResourceImport &import : plan.resources)
        {
            const auto logical_matches = std::count_if(
                resources_.begin(), resources_.end(), [&import](const auto &binding) {
                    return binding.logical == import.handle && binding.role == import.role;
                });
            if (logical_matches != 1)
            {
                error = "A compiled graph resource is missing a unique role-matched physical binding";
                return false;
            }
        }
        if (resources_.size() != plan.resources.size())
        {
            error = "Physical bindings contain an undeclared or foreign graph resource";
            return false;
        }
        for (const RenderGraphPhysicalResource &resource : resources_)
        {
            const auto import = std::find_if(
                plan.resources.begin(), plan.resources.end(), [&resource](const auto &entry) {
                    return entry.handle == resource.logical && entry.role == resource.role;
                });
            if (import == plan.resources.end() || !IsNonEmpty(resource))
            {
                error = "Physical binding kind, identity, role, or required group is invalid";
                return false;
            }
        }
        return !plan.compilation.graph || Validate(*plan.compilation.graph, error);
    }

    bool RenderGraphBindings::Validate(const CompiledRenderGraph &plan, std::string &error) const
    {
        if (validated_graph_id_ == plan.GraphId()) return true;
        const auto same_binding = [](const auto &left, const auto &right) {
            if (left.logical != right.logical || left.role != right.role ||
                left.physical.index() != right.physical.index()) return false;
            if (!std::holds_alternative<RenderTarget *>(left.physical))
                return left.physical == right.physical;
            if (left.target_handle != right.target_handle || left.color_textures != right.color_textures ||
                left.sampled_depth != right.sampled_depth ||
                left.texture_description.has_value() != right.texture_description.has_value()) return false;
            if (!left.texture_description) return true;
            const auto &a = *left.texture_description;
            const auto &b = *right.texture_description;
            return graphics::RenderTargetDescsShareStorage(a, b) &&
                (!a.depth || a.depth->load_op == b.depth->load_op);
        };
        for (const auto &certificate : certificates_)
        {
            if (certificate.graph_id == plan.GraphId() && resources_.size() == certificate.resources.size() &&
                std::equal(resources_.begin(), resources_.end(), certificate.resources.begin(), same_binding))
            {
                validated_graph_id_ = plan.GraphId();
                return true;
            }
        }
        const auto same_logical = [](const auto &left, const auto &right) {
            return left.index() == right.index() &&
                std::visit([](const auto &handle) { return handle.resource; }, left) ==
                std::visit([](const auto &handle) { return handle.resource; }, right);
        };
        const auto written = [&](const auto &logical) {
            for (const auto &pass : plan.Passes())
                for (const auto &use : pass.uses)
                    if (use.access == RenderGraphAccess::Write && same_logical(use.handle, logical)) return true;
            return false;
        };
        for (std::size_t index = 0; index < resources_.size(); ++index)
        {
            const auto &resource = resources_[index];
            if (!IsNonEmpty(resource) || resource.logical.index() != resource.physical.index() ||
                std::visit([](const auto &handle) { return handle.graph_id; }, resource.logical) != plan.GraphId())
            {
                error = "Physical binding has a foreign graph, wrong kind, or empty resource";
                return false;
            }
            const auto described = std::find_if(plan.Resources().begin(), plan.Resources().end(), [&](const auto &entry) {
                return same_logical(entry.handle, resource.logical);
            });
            if (described == plan.Resources().end())
            {
                error = "Physical binding names an undeclared or culled resource";
                return false;
            }
            if (described != plan.Resources().end() && described->texture)
            {
                auto expected = *described->texture;
                if (!resource.texture_description)
                {
                    error = "Declared texture description has no physical target";
                    return false;
                }
                if (described->frame_extent)
                {
                    expected.width = resource.texture_description->width;
                    expected.height = resource.texture_description->height;
                }
                if (!graphics::RenderTargetDescsShareStorage(expected, *resource.texture_description))
                {
                    error = "Physical target contradicts description of '" + described->name + "'";
                    return false;
                }
            }
            for (std::size_t other = 0; other < index; ++other)
            {
                const auto &previous = resources_[other];
                if (same_logical(previous.logical, resource.logical))
                {
                    if (previous.physical != resource.physical)
                    {
                        error = "Versions of a logical resource must share one physical binding";
                        return false;
                    }
                    continue;
                }
                if (previous.physical.index() != resource.physical.index()) continue;
                const bool overlaps = std::visit([&](const auto &physical) {
                    using T = std::decay_t<decltype(physical)>;
                    const auto *other_physical = std::get_if<T>(&previous.physical);
                    if constexpr (std::is_same_v<T, RenderTarget *>)
                    {
                        if (resource.target_handle == previous.target_handle) return true;
                        for (auto texture : resource.color_textures)
                            if (Contains<graphics::TextureHandle>(previous.color_textures, texture)) return true;
                        return resource.sampled_depth.IsValid() && resource.sampled_depth == previous.sampled_depth;
                    }
                    else
                    {
                        return std::any_of(physical.begin(), physical.end(), [&](const auto handle) {
                            return Contains<typename T::value_type>(*other_physical, handle);
                        });
                    }
                }, resource.physical);
                if (overlaps && (written(previous.logical) || written(resource.logical)))
                {
                    error = "Distinct logical resources alias mutable physical storage";
                    return false;
                }
            }
        }
        for (const auto &pass : plan.Passes())
        {
            graphics::RenderTargetHandle write_attachment;
            for (const auto &use : pass.uses)
            {
                const auto found = std::find_if(resources_.begin(), resources_.end(), [&](const auto &resource) {
                    return resource.logical == use.handle;
                });
                if (found == resources_.end() || !use.range.IsWholeResource())
                {
                    error = "Pass '" + pass.name + "' has a missing binding or unsupported resource range";
                    return false;
                }
                if (!std::holds_alternative<GraphTextureHandle>(use.handle)) continue;
                if (!found->texture_description)
                {
                    error = "Texture binding has no immutable description";
                    return false;
                }
                const auto &desc = *found->texture_description;
                const uint32_t count = static_cast<uint32_t>(desc.color_attachments.size());
                const uint32_t valid_mask = count >= 32 ? UINT32_MAX : (1u << count) - 1;
                if ((!use.scope.all && ((use.scope.color_mask & ~valid_mask) != 0 ||
                    (use.scope.depth && !desc.depth) || (use.scope.color_mask == 0 && !use.scope.depth))) ||
                    (use.usage == RenderGraphUsage::DepthAttachment && !desc.depth) ||
                    (use.usage == RenderGraphUsage::ColorAttachment && count == 0) ||
                    (use.usage == RenderGraphUsage::Sampled && use.scope.depth &&
                        (!desc.depth || !desc.depth->shader_readable)))
                {
                    error = "Pass '" + pass.name + "' has an incompatible attachment scope or usage";
                    return false;
                }
                const bool attachment = use.usage == RenderGraphUsage::ColorAttachment ||
                                        use.usage == RenderGraphUsage::DepthAttachment;
                if (attachment && use.access == RenderGraphAccess::Write)
                {
                    if (write_attachment.IsValid() && write_attachment != found->target_handle)
                    {
                        error = "A pass cannot write separate physical attachment targets";
                        return false;
                    }
                    write_attachment = found->target_handle;
                    if (!use.scope.all && (use.scope.color_mask != valid_mask ||
                        use.scope.depth != desc.depth.has_value()))
                    {
                        error = "Attachment recording requires the whole physical target";
                        return false;
                    }
                    if (use.usage == RenderGraphUsage::DepthAttachment &&
                        use.attachment_op != RenderGraphAttachmentOp::None &&
                        desc.depth->load_op != (use.attachment_op == RenderGraphAttachmentOp::Load
                            ? graphics::RenderTargetLoadOp::Load : graphics::RenderTargetLoadOp::Clear))
                    {
                        error = "Depth load override contradicts the physical target operation";
                        return false;
                    }
                    if (use.attachment_op != RenderGraphAttachmentOp::None &&
                        use.usage == RenderGraphUsage::ColorAttachment && count == 0)
                    {
                        error = "Explicit attachment load override requires color attachments";
                        return false;
                    }
                }
            }
            if (write_attachment.IsValid())
            {
                for (const auto &use : pass.uses)
                {
                    if (use.access != RenderGraphAccess::Read) continue;
                    const auto *texture = std::get_if<GraphTextureHandle>(&use.handle);
                    const auto *target = texture ? ResolveTexture(*texture) : nullptr;
                    if (target && target->GetHandle() == write_attachment)
                    {
                        error = "A pass cannot sample a target while recording its attachments";
                        return false;
                    }
                }
            }
        }
        validated_graph_id_ = plan.GraphId();
        // Retain a bounded set for alternating histories and frame-slot resources.
        if (certificates_.size() < 4) certificates_.push_back({plan.GraphId(), resources_});
        else
        {
            certificates_[next_certificate_] = {plan.GraphId(), resources_};
            next_certificate_ = (next_certificate_ + 1) % certificates_.size();
        }
        return true;
    }

    bool RenderGraphBindings::ApplyPassTransitions(
        const CompiledRenderGraph &plan, const CompiledRenderGraph::Pass &pass,
        graphics::CommandRecorder &recorder, std::string &error) const
    {
        if (pass.transition_offset + pass.transition_count > plan.Transitions().size())
        {
            error = "Pass transition range falls outside the compiled plan";
            return false;
        }
        if (validated_graph_id_ != plan.GraphId())
        for (const RenderGraphResourceUse &use : pass.uses)
        {
            if (const auto *texture = std::get_if<GraphTextureHandle>(&use.handle))
            {
                if (ResolveTexture(*texture) == nullptr)
                {
                    error = "Pass uses a texture without a physical binding";
                    return false;
                }
            }
            else if (const auto *buffer = std::get_if<GraphBufferHandle>(&use.handle))
            {
                if (ResolveBuffers(*buffer).empty())
                {
                    error = "Pass uses a buffer group without physical members";
                    return false;
                }
            }
            else if (ResolveAccelerationStructures(
                         std::get<GraphAccelerationStructureHandle>(use.handle)).empty())
            {
                error = "Pass uses an acceleration structure without physical members";
                return false;
            }
        }

        const auto &transitions = plan.Transitions();
        for (std::size_t index = 0; index < pass.transition_count; ++index)
        {
            const RenderGraphTransitionIntent &intent =
                transitions[pass.transition_offset + index];
            const graphics::ResourceUsage usage = ToResourceUsage(intent.usage);
            if (const auto *texture = std::get_if<GraphTextureHandle>(&intent.handle))
            {
                RenderTarget *target = ResolveTexture(*texture);
                if (target == nullptr || !recorder.RequireRenderTargetUsage(
                                             target->GetHandle(), usage,
                                             ToAttachmentScope(intent.scope), ToPipelineStage(intent.stage)))
                {
                    error = "Render target usage requirement failed for '" + intent.resource_name + "'";
                    return false;
                }
            }
            else if (const auto *buffer = std::get_if<GraphBufferHandle>(&intent.handle))
            {
                for (const graphics::BufferHandle physical : ResolveBuffers(*buffer))
                {
                    if (!recorder.RequireBufferUsage(physical, usage, ToPipelineStage(intent.stage)))
                    {
                        error = "Buffer group usage requirement failed for '" + intent.resource_name + "'";
                        return false;
                    }
                }
            }
            else
            {
                const auto handle = std::get<GraphAccelerationStructureHandle>(intent.handle);
                for (const graphics::AccelerationStructureHandle physical :
                     ResolveAccelerationStructures(handle))
                {
                    if (!recorder.RequireAccelerationStructureUsage(physical, usage, ToPipelineStage(intent.stage)))
                    {
                        error = "Acceleration structure group usage requirement failed for '" + intent.resource_name + "'";
                        return false;
                    }
                }
            }
        }
        return true;
    }

    RenderTarget *RenderGraphBindings::ResolveWriteAttachment(
        const CompiledRenderGraph::Pass &pass) const
    {
        for (const RenderGraphResourceUse &use : pass.uses)
        {
            if (use.access == RenderGraphAccess::Write &&
                (use.usage == RenderGraphUsage::ColorAttachment ||
                 use.usage == RenderGraphUsage::DepthAttachment))
            {
                if (const auto *texture = std::get_if<GraphTextureHandle>(&use.handle))
                {
                    return ResolveTexture(*texture);
                }
            }
        }
        return nullptr;
    }

    RenderTarget *RenderGraphBindings::ResolveTexture(GraphTextureHandle handle) const noexcept
    {
        const RenderFrameGraphResourceHandle logical = handle;
        const auto it = std::find_if(resources_.begin(), resources_.end(),
                                     [&logical](const auto &resource) {
                                         return resource.logical == logical;
                                     });
        if (it == resources_.end())
        {
            return nullptr;
        }
        const auto *target = std::get_if<RenderTarget *>(&it->physical);
        return target != nullptr ? *target : nullptr;
    }

    std::span<const graphics::BufferHandle> RenderGraphBindings::ResolveBuffers(
        GraphBufferHandle handle) const noexcept
    {
        const RenderFrameGraphResourceHandle logical = handle;
        const auto it = std::find_if(resources_.begin(), resources_.end(),
                                     [&logical](const auto &resource) {
                                         return resource.logical == logical;
                                     });
        if (it == resources_.end())
        {
            return {};
        }
        const auto *buffers = std::get_if<std::vector<graphics::BufferHandle>>(&it->physical);
        return buffers != nullptr ? std::span<const graphics::BufferHandle>(*buffers)
                                  : std::span<const graphics::BufferHandle>{};
    }

    std::span<const graphics::AccelerationStructureHandle>
    RenderGraphBindings::ResolveAccelerationStructures(
        GraphAccelerationStructureHandle handle) const noexcept
    {
        const RenderFrameGraphResourceHandle logical = handle;
        const auto it = std::find_if(resources_.begin(), resources_.end(),
                                     [&logical](const auto &resource) {
                                         return resource.logical == logical;
                                     });
        if (it == resources_.end())
        {
            return {};
        }
        const auto *structures = std::get_if<
            std::vector<graphics::AccelerationStructureHandle>>(&it->physical);
        return structures != nullptr
                   ? std::span<const graphics::AccelerationStructureHandle>(*structures)
                   : std::span<const graphics::AccelerationStructureHandle>{};
    }
}
