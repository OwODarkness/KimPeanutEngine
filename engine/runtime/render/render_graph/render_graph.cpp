#include "render_graph.h"
#include "render_graph_observation.h"
#include "graphics/backend/common/render_target_validation.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <queue>
#include <set>
#include <type_traits>
#include <utility>

namespace kpengine::render
{
    namespace
    {
        std::atomic<uint64_t> next_graph_id{1};

        std::size_t ToIndex(GraphPassId pass) noexcept
        {
            return static_cast<std::size_t>(pass.index);
        }

        struct LifetimeKey
        {
            uint8_t kind = 0;
            uint32_t resource = 0;
            uint32_t version = 0;

            friend bool operator<(const LifetimeKey &left, const LifetimeKey &right) noexcept
            {
                if (left.kind != right.kind)
                {
                    return left.kind < right.kind;
                }
                if (left.resource != right.resource)
                {
                    return left.resource < right.resource;
                }
                return left.version < right.version;
            }
        };

        bool IsReadUsage(RenderGraphUsage usage) noexcept
        {
            return usage == RenderGraphUsage::Sampled ||
                   usage == RenderGraphUsage::TransferSource ||
                   usage == RenderGraphUsage::AccelerationStructureBuildInput ||
                   usage == RenderGraphUsage::AccelerationStructureRead ||
                   usage == RenderGraphUsage::StorageRead || usage == RenderGraphUsage::IndirectArguments ||
                   usage == RenderGraphUsage::VertexInput || usage == RenderGraphUsage::IndexInput;
        }

        bool IsWriteUsage(RenderGraphUsage usage) noexcept
        {
            return usage == RenderGraphUsage::ColorAttachment ||
                   usage == RenderGraphUsage::DepthAttachment ||
                   usage == RenderGraphUsage::TransferDestination ||
                   usage == RenderGraphUsage::AccelerationStructureBuildOutput ||
                   usage == RenderGraphUsage::StorageWrite;
        }
    }

    bool CompiledRenderGraph::ContainsPass(GraphPassId id) const noexcept
    {
        return FindPass(id) != nullptr;
    }

    const CompiledRenderGraph::Pass *CompiledRenderGraph::FindPass(GraphPassId id) const noexcept
    {
        if (id.graph_id != graph_id_)
        {
            return nullptr;
        }
        for (const Pass &pass : passes_)
        {
            if (pass.id == id)
            {
                return &pass;
            }
        }
        return nullptr;
    }

    uint64_t RenderGraphBuilder::AllocateGraphId() noexcept
    {
        return next_graph_id.fetch_add(1, std::memory_order_relaxed);
    }

    RenderGraphBuilder::RenderGraphBuilder() : graph_id_(AllocateGraphId())
    {
    }

    bool RenderGraphBuilder::HasResourceName(const std::string &name) const noexcept
    {
        return std::any_of(textures_.begin(), textures_.end(), [&](const TextureRecord &record) {
                   return record.name == name;
               }) ||
               std::any_of(buffers_.begin(), buffers_.end(), [&](const BufferRecord &record) {
                   return record.name == name;
               }) ||
               std::any_of(acceleration_structures_.begin(), acceleration_structures_.end(),
                           [&](const AccelerationStructureRecord &record) {
                               return record.name == name;
                           });
    }

    bool RenderGraphBuilder::IsValidPass(GraphPassId pass) const noexcept
    {
        return pass.graph_id == graph_id_ && pass.index < passes_.size();
    }

    bool RenderGraphBuilder::IsValidTexture(GraphTextureHandle texture) const noexcept
    {
        return texture.graph_id == graph_id_ && texture.resource < textures_.size() &&
               texture.version < textures_[texture.resource].versions.size();
    }

    bool RenderGraphBuilder::IsValidBuffer(GraphBufferHandle buffer) const noexcept
    {
        return buffer.graph_id == graph_id_ && buffer.resource < buffers_.size() &&
               buffer.version < buffers_[buffer.resource].versions.size();
    }

    bool RenderGraphBuilder::IsValidAccelerationStructure(
        GraphAccelerationStructureHandle acceleration_structure) const noexcept
    {
        return acceleration_structure.graph_id == graph_id_ &&
               acceleration_structure.resource < acceleration_structures_.size() &&
               acceleration_structure.version <
                   acceleration_structures_[acceleration_structure.resource].versions.size();
    }

    void RenderGraphBuilder::RecordDeclarationError(std::string message)
    {
        declaration_errors_.push_back(std::move(message));
    }

    GraphTextureHandle RenderGraphBuilder::CreateTexture(std::string name,
                                                         std::optional<uint64_t> transient_key)
    {
        const GraphTextureHandle invalid{graph_id_, GraphTextureHandle::InvalidIndex,
                                         GraphTextureHandle::InvalidIndex};
        if (name.empty() || HasResourceName(name))
        {
            RecordDeclarationError("A render graph texture requires a unique non-empty name.");
            return invalid;
        }
        const uint32_t resource = static_cast<uint32_t>(textures_.size());
        textures_.push_back(TextureRecord{std::move(name), RenderGraphResourceLifetime::Transient,
                                          transient_key,
                                          std::vector<TextureVersion>{{std::nullopt, false}}, 0});
        return GraphTextureHandle{graph_id_, resource, 0};
    }

    GraphTextureHandle RenderGraphBuilder::ImportTexture(std::string name)
    {
        const GraphTextureHandle invalid{graph_id_, GraphTextureHandle::InvalidIndex,
                                         GraphTextureHandle::InvalidIndex};
        if (name.empty() || HasResourceName(name))
        {
            RecordDeclarationError("An imported render graph texture requires a unique non-empty name.");
            return invalid;
        }
        const uint32_t resource = static_cast<uint32_t>(textures_.size());
        // An imported resource is produced outside the graph, so it carries no
        // transient key: the graph borrows it rather than asking for one.
        textures_.push_back(TextureRecord{std::move(name), RenderGraphResourceLifetime::Imported,
                                          std::nullopt,
                                          std::vector<TextureVersion>{{std::nullopt, true}}, 0});
        return GraphTextureHandle{graph_id_, resource, 0};
    }

    GraphBufferHandle RenderGraphBuilder::CreateBuffer(std::string name)
    {
        const GraphBufferHandle invalid{graph_id_, GraphBufferHandle::InvalidIndex,
                                        GraphBufferHandle::InvalidIndex};
        if (name.empty() || HasResourceName(name))
        {
            RecordDeclarationError("A render graph buffer requires a unique non-empty name.");
            return invalid;
        }
        const uint32_t resource = static_cast<uint32_t>(buffers_.size());
        buffers_.push_back(BufferRecord{std::move(name), RenderGraphResourceLifetime::Transient,
                                        std::vector<BufferVersion>{{std::nullopt, false}}, 0});
        return GraphBufferHandle{graph_id_, resource, 0};
    }

    GraphBufferHandle RenderGraphBuilder::ImportBuffer(std::string name)
    {
        const GraphBufferHandle invalid{graph_id_, GraphBufferHandle::InvalidIndex,
                                        GraphBufferHandle::InvalidIndex};
        if (name.empty() || HasResourceName(name))
        {
            RecordDeclarationError("An imported render graph buffer requires a unique non-empty name.");
            return invalid;
        }
        const uint32_t resource = static_cast<uint32_t>(buffers_.size());
        buffers_.push_back(BufferRecord{std::move(name), RenderGraphResourceLifetime::Imported,
                                        std::vector<BufferVersion>{{std::nullopt, true}}, 0});
        return GraphBufferHandle{graph_id_, resource, 0};
    }

    GraphAccelerationStructureHandle RenderGraphBuilder::ImportAccelerationStructure(
        std::string name)
    {
        const GraphAccelerationStructureHandle invalid{
            graph_id_, GraphAccelerationStructureHandle::InvalidIndex,
            GraphAccelerationStructureHandle::InvalidIndex};
        if (name.empty() || HasResourceName(name))
        {
            RecordDeclarationError(
                "An imported render graph acceleration structure requires a unique non-empty name.");
            return invalid;
        }
        const uint32_t resource = static_cast<uint32_t>(acceleration_structures_.size());
        acceleration_structures_.push_back(
            AccelerationStructureRecord{std::move(name), RenderGraphResourceLifetime::Imported,
                                        std::vector<AccelerationStructureVersion>{{std::nullopt, true}},
                                        0});
        return GraphAccelerationStructureHandle{graph_id_, resource, 0};
    }

    bool RenderGraphBuilder::DescribeTexture(GraphTextureHandle texture,
                                              graphics::RenderTargetDesc description, bool frame_extent, uint32_t frame_extent_shift)
    {
        if (!IsValidTexture(texture))
        {
            RecordDeclarationError("Texture description references a foreign or stale handle.");
            return false;
        }
        if (frame_extent_shift > 12 || (!frame_extent && frame_extent_shift))
        {
            RecordDeclarationError("Invalid frame extent shift.");
            return false;
        }
        if (frame_extent) description.width = description.height = 1;
        std::string error;
        if (!graphics::ValidateRenderTargetDesc(description, &error))
        {
            RecordDeclarationError("Texture '" + textures_[texture.resource].name + "': " + error);
            return false;
        }
        auto &resource = textures_[texture.resource];
        resource.description = std::move(description);
        resource.frame_extent = frame_extent;
        resource.frame_extent_shift = frame_extent_shift;
        return true;
    }

    bool RenderGraphBuilder::DescribeBuffer(GraphBufferHandle buffer, graphics::BufferDesc description)
    {
        if (!IsValidBuffer(buffer) || description.capacity_bytes == 0)
        {
            RecordDeclarationError("Buffer description requires a live logical handle and nonzero capacity.");
            return false;
        }
        buffers_[buffer.resource].description = description;
        return true;
    }

    RenderGraphPassRef RenderGraphBuilder::AddPass(RenderGraphPassDesc desc, std::source_location source)
    {
        desc.observation.source = source;
        const GraphPassId pass{graph_id_, static_cast<uint32_t>(passes_.size())};
        passes_.push_back(PassRecord{std::move(desc), {}, {}, {}, {}, {}});
        return RenderGraphPassRef(*this, pass);
    }

    GraphTextureHandle RenderGraphBuilder::CurrentVersion(GraphTextureHandle texture) const noexcept
    {
        if (texture.graph_id != graph_id_ || texture.resource >= textures_.size())
        {
            return texture;
        }
        return GraphTextureHandle{graph_id_, texture.resource,
                                  textures_[texture.resource].latest_version};
    }

    GraphBufferHandle RenderGraphBuilder::CurrentVersion(GraphBufferHandle buffer) const noexcept
    {
        if (buffer.graph_id != graph_id_ || buffer.resource >= buffers_.size())
        {
            return buffer;
        }
        return GraphBufferHandle{graph_id_, buffer.resource,
                                 buffers_[buffer.resource].latest_version};
    }

    GraphAccelerationStructureHandle RenderGraphBuilder::CurrentVersion(
        GraphAccelerationStructureHandle acceleration_structure) const noexcept
    {
        if (acceleration_structure.graph_id != graph_id_ ||
            acceleration_structure.resource >= acceleration_structures_.size())
        {
            return acceleration_structure;
        }
        return GraphAccelerationStructureHandle{
            graph_id_, acceleration_structure.resource,
            acceleration_structures_[acceleration_structure.resource].latest_version};
    }

    RenderGraphPassRef &RenderGraphPassRef::Read(GraphTextureHandle texture, RenderGraphUsage usage,
                                                 RenderGraphAttachmentScope scope, RenderGraphStage stage)
    {
        if (builder_ != nullptr)
        {
            builder_->ReadTexture(pass_, builder_->CurrentVersion(texture), usage, scope, stage);
        }
        return *this;
    }

    RenderGraphPassRef &RenderGraphPassRef::Read(GraphBufferHandle buffer, RenderGraphUsage usage,
                                               RenderGraphStage stage)
    {
        if (builder_ != nullptr)
        {
            builder_->ReadBuffer(pass_, builder_->CurrentVersion(buffer), usage, stage);
        }
        return *this;
    }

    RenderGraphPassRef &RenderGraphPassRef::Read(
        GraphAccelerationStructureHandle acceleration_structure, RenderGraphUsage usage,
        RenderGraphStage stage)
    {
        if (builder_ != nullptr)
        {
            builder_->ReadAccelerationStructure(pass_, builder_->CurrentVersion(acceleration_structure),
                                                usage, stage);
        }
        return *this;
    }

    RenderGraphPassRef &RenderGraphPassRef::Write(GraphTextureHandle texture, RenderGraphUsage usage,
                                                  RenderGraphAttachmentOp attachment_op,
                                                  RenderGraphAttachmentScope scope, RenderGraphStage stage)
    {
        if (builder_ != nullptr)
        {
            // A rejected write records a declaration error, which Compile reports.
            builder_->WriteTexture(pass_, builder_->CurrentVersion(texture), usage, attachment_op,
                                   scope, stage);
        }
        return *this;
    }

    RenderGraphPassRef &RenderGraphPassRef::Write(GraphBufferHandle buffer, RenderGraphUsage usage,
                                                  RenderGraphAttachmentOp attachment_op, RenderGraphStage stage)
    {
        if (builder_ != nullptr)
        {
            builder_->WriteBuffer(pass_, builder_->CurrentVersion(buffer), usage, attachment_op, stage);
        }
        return *this;
    }

    RenderGraphPassRef &RenderGraphPassRef::Write(
        GraphAccelerationStructureHandle acceleration_structure, RenderGraphUsage usage)
    {
        if (builder_ != nullptr)
        {
            builder_->WriteAccelerationStructure(pass_,
                                                 builder_->CurrentVersion(acceleration_structure),
                                                 usage);
        }
        return *this;
    }

    RenderGraphPassRef &RenderGraphPassRef::DependsOn(GraphPassId dependency)
    {
        if (builder_ != nullptr)
        {
            builder_->AddDependency(pass_, dependency);
        }
        return *this;
    }

    bool RenderGraphBuilder::ReadTexture(GraphPassId pass, GraphTextureHandle texture,
                                         RenderGraphUsage usage,
                                         RenderGraphAttachmentScope scope, RenderGraphStage stage)
    {
        if (!IsValidPass(pass) || !IsValidTexture(texture))
        {
            RecordDeclarationError("A render graph texture read references an invalid handle.");
            return false;
        }
        passes_[ToIndex(pass)].uses.push_back(
            {texture, RenderGraphAccess::Read, usage, RenderGraphAttachmentOp::None, {}, scope, stage});
        return true;
    }

    bool RenderGraphBuilder::ReadBuffer(GraphPassId pass, GraphBufferHandle buffer,
                                        RenderGraphUsage usage, RenderGraphStage stage)
    {
        if (!IsValidPass(pass) || !IsValidBuffer(buffer))
        {
            RecordDeclarationError("A render graph buffer read references an invalid handle.");
            return false;
        }
        passes_[ToIndex(pass)].uses.push_back(
            {buffer, RenderGraphAccess::Read, usage, RenderGraphAttachmentOp::None, {}, {}, stage});
        return true;
    }

    bool RenderGraphBuilder::ReadAccelerationStructure(
        GraphPassId pass, GraphAccelerationStructureHandle acceleration_structure,
        RenderGraphUsage usage, RenderGraphStage stage)
    {
        if (!IsValidPass(pass) || !IsValidAccelerationStructure(acceleration_structure))
        {
            RecordDeclarationError(
                "A render graph acceleration structure read references an invalid handle.");
            return false;
        }
        passes_[ToIndex(pass)].uses.push_back(
            {acceleration_structure, RenderGraphAccess::Read, usage,
             RenderGraphAttachmentOp::None, {}, {}, stage});
        return true;
    }

    std::optional<GraphAccelerationStructureHandle>
    RenderGraphBuilder::WriteAccelerationStructure(
        GraphPassId pass, GraphAccelerationStructureHandle previous_version,
        RenderGraphUsage usage)
    {
        if (!IsValidPass(pass) || !IsValidAccelerationStructure(previous_version))
        {
            RecordDeclarationError(
                "A render graph acceleration structure write references an invalid handle.");
            return std::nullopt;
        }
        AccelerationStructureRecord &record =
            acceleration_structures_[previous_version.resource];
        if (previous_version.version != record.latest_version)
        {
            RecordDeclarationError(
                "A render graph acceleration structure write must extend the latest resource version.");
            return std::nullopt;
        }
        PassRecord &pass_record = passes_[ToIndex(pass)];
        if (std::find(pass_record.written_acceleration_structures.begin(),
                      pass_record.written_acceleration_structures.end(),
                      previous_version.resource) !=
            pass_record.written_acceleration_structures.end())
        {
            RecordDeclarationError(
                "A render graph pass writes one acceleration structure resource more than once.");
            return std::nullopt;
        }
        const uint32_t version = static_cast<uint32_t>(record.versions.size());
        record.versions.push_back(AccelerationStructureVersion{pass, false});
        record.latest_version = version;
        pass_record.written_acceleration_structures.push_back(previous_version.resource);
        const GraphAccelerationStructureHandle output{graph_id_, previous_version.resource, version};
        pass_record.uses.push_back(
            {output, RenderGraphAccess::Write, usage, RenderGraphAttachmentOp::None, {}, {}, {}});
        return output;
    }

    std::optional<GraphTextureHandle> RenderGraphBuilder::WriteTexture(
        GraphPassId pass, GraphTextureHandle previous_version, RenderGraphUsage usage,
        RenderGraphAttachmentOp attachment_op, RenderGraphAttachmentScope scope, RenderGraphStage stage)
    {
        if (!IsValidPass(pass) || !IsValidTexture(previous_version))
        {
            RecordDeclarationError("A render graph texture write references an invalid handle.");
            return std::nullopt;
        }
        TextureRecord &record = textures_[previous_version.resource];
        if (previous_version.version != record.latest_version)
        {
            RecordDeclarationError("A render graph texture write must extend the latest resource version.");
            return std::nullopt;
        }
        PassRecord &pass_record = passes_[ToIndex(pass)];
        if (std::find(pass_record.written_textures.begin(), pass_record.written_textures.end(),
                      previous_version.resource) != pass_record.written_textures.end())
        {
            RecordDeclarationError("A render graph pass writes one texture resource more than once.");
            return std::nullopt;
        }
        const uint32_t version = static_cast<uint32_t>(record.versions.size());
        record.versions.push_back(TextureVersion{pass, false});
        record.latest_version = version;
        pass_record.written_textures.push_back(previous_version.resource);
        const GraphTextureHandle output{graph_id_, previous_version.resource, version};
        pass_record.uses.push_back(
            {output, RenderGraphAccess::Write, usage, attachment_op, {}, scope, stage});
        return output;
    }

    std::optional<GraphBufferHandle> RenderGraphBuilder::WriteBuffer(
        GraphPassId pass, GraphBufferHandle previous_version, RenderGraphUsage usage,
        RenderGraphAttachmentOp attachment_op, RenderGraphStage stage)
    {
        if (!IsValidPass(pass) || !IsValidBuffer(previous_version))
        {
            RecordDeclarationError("A render graph buffer write references an invalid handle.");
            return std::nullopt;
        }
        BufferRecord &record = buffers_[previous_version.resource];
        if (previous_version.version != record.latest_version)
        {
            RecordDeclarationError("A render graph buffer write must extend the latest resource version.");
            return std::nullopt;
        }
        PassRecord &pass_record = passes_[ToIndex(pass)];
        if (std::find(pass_record.written_buffers.begin(), pass_record.written_buffers.end(),
                      previous_version.resource) != pass_record.written_buffers.end())
        {
            RecordDeclarationError("A render graph pass writes one buffer resource more than once.");
            return std::nullopt;
        }
        const uint32_t version = static_cast<uint32_t>(record.versions.size());
        record.versions.push_back(BufferVersion{pass, false});
        record.latest_version = version;
        pass_record.written_buffers.push_back(previous_version.resource);
        const GraphBufferHandle output{graph_id_, previous_version.resource, version};
        // A buffer has no attachments, so a use of one never carries a scope.
        pass_record.uses.push_back(
            {output, RenderGraphAccess::Write, usage, attachment_op, {}, {}, stage});
        return output;
    }

    bool RenderGraphBuilder::AddDependency(GraphPassId pass, GraphPassId dependency)
    {
        if (!IsValidPass(pass) || !IsValidPass(dependency) || pass == dependency)
        {
            RecordDeclarationError("A render graph pass dependency references an invalid or self pass.");
            return false;
        }
        passes_[ToIndex(pass)].explicit_dependencies.push_back(dependency);
        return true;
    }

    bool RenderGraphBuilder::ExportTexture(GraphTextureHandle texture, std::string export_name)
    {
        if (!IsValidTexture(texture) || export_name.empty())
        {
            RecordDeclarationError("A render graph texture export references an invalid handle or name.");
            return false;
        }
        exports_.push_back({texture, std::move(export_name)});
        return true;
    }

    bool RenderGraphBuilder::ExportBuffer(GraphBufferHandle buffer, std::string export_name)
    {
        if (!IsValidBuffer(buffer) || export_name.empty())
        {
            RecordDeclarationError("A render graph buffer export references an invalid handle or name.");
            return false;
        }
        exports_.push_back({buffer, std::move(export_name)});
        return true;
    }

    bool RenderGraphBuilder::ExportAccelerationStructure(
        GraphAccelerationStructureHandle acceleration_structure, std::string export_name)
    {
        if (!IsValidAccelerationStructure(acceleration_structure) || export_name.empty())
        {
            RecordDeclarationError(
                "A render graph acceleration structure export references an invalid handle or name.");
            return false;
        }
        exports_.push_back({acceleration_structure, std::move(export_name)});
        return true;
    }

    RenderGraphCompileResult RenderGraphBuilder::Compile() const
    {
        RenderGraphCompileResult result;
        for (const std::string &error : declaration_errors_)
        {
            result.diagnostics.push_back({RenderGraphDiagnosticCode::InvalidDeclaration, error});
        }

        std::set<std::string> pass_names;
        std::set<uint64_t> pass_keys;
        std::size_t external_terminal_count = 0;
        for (const PassRecord &pass : passes_)
        {
            const auto instance_id = pass.desc.observation.instance_id.empty()
                ? MakeGraphInstanceId(pass.desc.name) : pass.desc.observation.instance_id;
            if (pass.desc.name.empty() || !pass_names.insert(instance_id).second)
            {
                result.diagnostics.push_back(
                    {RenderGraphDiagnosticCode::DuplicateName,
                     "Render graph instance IDs must be unique; pass names must be non-empty."});
            }
            std::set<std::string> metric_ids;
            if (pass.desc.observation.metrics.size() > 32)
                result.diagnostics.push_back({RenderGraphDiagnosticCode::InvalidDeclaration, "A pass supports at most 32 custom metrics."});
            for (const auto &metric : pass.desc.observation.metrics)
                if (metric.id.empty() || !metric_ids.insert(metric.id).second)
                    result.diagnostics.push_back({RenderGraphDiagnosticCode::InvalidDeclaration, "Custom metric IDs must be non-empty and unique per pass."});
            // Only enabled passes reach an executor, so a key shared with a
            // disabled pass cannot be dispatched ambiguously.
            if (pass.desc.user_key.has_value() && pass.desc.enabled &&
                !pass_keys.insert(*pass.desc.user_key).second)
            {
                result.diagnostics.push_back(
                    {RenderGraphDiagnosticCode::DuplicatePassKey,
                     "Enabled render graph passes must not share a caller-owned pass key."});
            }
            if (pass.desc.condition == RenderGraphPassCondition::Always && !pass.desc.enabled)
            {
                result.diagnostics.push_back(
                    {RenderGraphDiagnosticCode::InvalidDeclaration,
                     "An Always render graph pass cannot be disabled."});
            }
            if (pass.desc.owner == RenderGraphPassOwner::External)
            {
                if (!pass.desc.terminal || !pass.desc.side_effect)
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::InvalidDeclaration,
                         "An external render graph pass must be a side-effect terminal."});
                }
                ++external_terminal_count;
            }
            else if (pass.desc.terminal)
            {
                result.diagnostics.push_back(
                    {RenderGraphDiagnosticCode::InvalidDeclaration,
                     "Only an external render graph pass may be terminal."});
            }
        }
        if (external_terminal_count > 1)
        {
            result.diagnostics.push_back(
                {RenderGraphDiagnosticCode::InvalidDeclaration,
                 "A render graph may contain only one external terminal pass."});
        }

        std::set<std::string> export_names;
        for (const ExportRecord &export_record : exports_)
        {
            if (!export_names.insert(export_record.name).second)
            {
                result.diagnostics.push_back(
                    {RenderGraphDiagnosticCode::DuplicateExport,
                     "Render graph export names must be unique."});
            }
        }

        const std::size_t pass_count = passes_.size();
        std::vector<std::vector<std::size_t>> edges(pass_count);
        std::vector<std::vector<std::size_t>> reverse_edges(pass_count);
        struct DependencyRecord
        {
            std::size_t producer;
            std::size_t consumer;
            RenderGraphDependencyKind kind;
            std::optional<RenderGraphResourceHandle> resource;
            std::string source_field;
        };
        std::vector<DependencyRecord> dependency_records;
        const auto add_edge = [&](std::size_t producer, std::size_t consumer,
                                  RenderGraphDependencyKind kind,
                                  std::optional<RenderGraphResourceHandle> resource,
                                  std::string source_field) {
            if (producer == consumer)
            {
                result.diagnostics.push_back(
                    {RenderGraphDiagnosticCode::Cycle,
                     "A render graph pass depends on itself through resource flow."});
                return;
            }
            dependency_records.push_back(
                {producer, consumer, kind, std::move(resource), std::move(source_field)});
            edges[producer].push_back(consumer);
            reverse_edges[consumer].push_back(producer);
        };

        const auto add_producer_edge = [&](const std::optional<GraphPassId> &producer,
                                           GraphPassId consumer,
                                           const RenderGraphResourceUse &use,
                                           bool preserving = false) {
            if (!producer.has_value())
            {
                return;
            }
            if (!IsValidPass(*producer) || !IsValidPass(consumer))
            {
                result.diagnostics.push_back(
                    {RenderGraphDiagnosticCode::InvalidDependency,
                     "Render graph resource flow references an invalid producer or consumer."});
                return;
            }
            const PassRecord &producer_record = passes_[ToIndex(*producer)];
            const PassRecord &consumer_record = passes_[ToIndex(consumer)];
            if (!producer_record.desc.enabled && consumer_record.desc.enabled)
            {
                result.diagnostics.push_back(
                    {RenderGraphDiagnosticCode::ConditionalDependency,
                     "An enabled render graph pass depends on a disabled conditional producer."});
            }
            RenderGraphResourceHandle input = use.handle;
            if (preserving)
                std::visit([](auto &handle) { --handle.version; }, input);
            add_edge(ToIndex(*producer), ToIndex(consumer),
                     preserving ? RenderGraphDependencyKind::PreservingWrite
                                : RenderGraphDependencyKind::ContentRead,
                     input, preserving ? "writes.previous" : "reads");
        };

        for (std::size_t pass_index = 0; pass_index < pass_count; ++pass_index)
        {
            const GraphPassId pass{graph_id_, static_cast<uint32_t>(pass_index)};
            const PassRecord &record = passes_[pass_index];
            for (const RenderGraphResourceUse &use : record.uses)
            {
                if (record.desc.owner == RenderGraphPassOwner::External &&
                    use.access == RenderGraphAccess::Write)
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::InvalidDeclaration,
                         "An external terminal render graph pass cannot write resources."});
                }
                if (use.usage != RenderGraphUsage::Undefined)
                {
                    // An attachment or transfer destination is written; a sampled
                    // or transfer source read is read. A use whose declared usage
                    // contradicts its access would compile a nonsensical
                    // transition requirement.
                    const bool requires_write = IsWriteUsage(use.usage);
                    const bool requires_read = IsReadUsage(use.usage);
                    if ((requires_write && use.access != RenderGraphAccess::Write) ||
                        (requires_read && use.access != RenderGraphAccess::Read))
                    {
                        result.diagnostics.push_back(
                            {RenderGraphDiagnosticCode::InvalidUsage,
                             "A render graph use declares a usage that contradicts its access."});
                    }
                    const bool is_attachment = use.usage == RenderGraphUsage::ColorAttachment ||
                                               use.usage == RenderGraphUsage::DepthAttachment;
                    if (use.attachment_op != RenderGraphAttachmentOp::None && !is_attachment)
                    {
                        result.diagnostics.push_back(
                            {RenderGraphDiagnosticCode::InvalidUsage,
                             "A render graph attachment operation requires an attachment usage."});
                    }
                }
                const bool as_usage = use.usage == RenderGraphUsage::AccelerationStructureBuildOutput ||
                                      use.usage == RenderGraphUsage::AccelerationStructureRead;
                const bool attachment = use.usage == RenderGraphUsage::ColorAttachment ||
                                        use.usage == RenderGraphUsage::DepthAttachment;
                const bool shader_usage = use.usage == RenderGraphUsage::Sampled ||
                    use.usage == RenderGraphUsage::StorageRead || use.usage == RenderGraphUsage::StorageWrite ||
                    use.usage == RenderGraphUsage::AccelerationStructureRead;
                const bool transfer_usage = use.usage == RenderGraphUsage::TransferSource ||
                                            use.usage == RenderGraphUsage::TransferDestination;
                const bool shader_stage = use.stage == RenderGraphStage::FragmentShader ||
                    use.stage == RenderGraphStage::VertexShader ||
                    use.stage == RenderGraphStage::ComputeShader || use.stage == RenderGraphStage::RayTracingShader;
                const bool input_usage = use.usage == RenderGraphUsage::VertexInput || use.usage == RenderGraphUsage::IndexInput;
                const bool indirect_usage = use.usage == RenderGraphUsage::IndirectArguments;
                if ((input_usage && use.stage != RenderGraphStage::VertexInput) ||
                    (indirect_usage && use.stage != RenderGraphStage::DrawIndirect))
                    result.diagnostics.push_back({RenderGraphDiagnosticCode::InvalidUsage,
                        "Buffer input and indirect uses require explicit stage intent.", pass, {}, "uses.stage"});
                if (use.stage != RenderGraphStage::None &&
                    !(shader_stage && shader_usage) && !(use.stage == RenderGraphStage::Transfer && transfer_usage) &&
                    !(use.stage == RenderGraphStage::VertexInput && input_usage) &&
                    !(use.stage == RenderGraphStage::DrawIndirect && indirect_usage))
                {
                    result.diagnostics.push_back({RenderGraphDiagnosticCode::InvalidUsage,
                        "Pass '" + record.desc.name + "' declares an incompatible stage and usage.",
                        pass, {}, "uses.stage"});
                }
                if (!use.range.IsWholeResource() ||
                    ((input_usage || indirect_usage) && !std::holds_alternative<GraphBufferHandle>(use.handle)) ||
                    (!use.scope.all && use.scope.color_mask == 0 && !use.scope.depth) ||
                    (as_usage && !std::holds_alternative<GraphAccelerationStructureHandle>(use.handle)) ||
                    (std::holds_alternative<GraphAccelerationStructureHandle>(use.handle) &&
                        use.usage != RenderGraphUsage::Undefined && !as_usage &&
                        use.usage != RenderGraphUsage::AccelerationStructureBuildInput) ||
                    (use.usage == RenderGraphUsage::AccelerationStructureBuildInput &&
                        std::holds_alternative<GraphTextureHandle>(use.handle)) ||
                    (attachment && !std::holds_alternative<GraphTextureHandle>(use.handle)))
                {
                    result.diagnostics.push_back({RenderGraphDiagnosticCode::InvalidUsage,
                        "Pass '" + record.desc.name + "' has an unsupported resource kind, range or scope.",
                        pass, {}, "uses"});
                }
                if (const auto *texture = std::get_if<GraphTextureHandle>(&use.handle))
                {
                    if (!IsValidTexture(*texture))
                    {
                        result.diagnostics.push_back(
                            {RenderGraphDiagnosticCode::InvalidHandle,
                             "A render graph pass contains an invalid texture handle."});
                        continue;
                    }
                    const TextureVersion &version = textures_[texture->resource].versions[texture->version];
                    if (use.access == RenderGraphAccess::Read && !version.imported &&
                        !version.producer.has_value())
                    {
                        result.diagnostics.push_back(
                            {RenderGraphDiagnosticCode::MissingProducer,
                             "A render graph texture is read without an imported or produced version."});
                    }
                    if (use.access == RenderGraphAccess::Read)
                    {
                        add_producer_edge(version.producer, pass, use);
                    }
                    else if (use.attachment_op != RenderGraphAttachmentOp::Clear &&
                             texture->version > 0)
                    {
                        // A preserving/update write consumes the previous
                        // version even when the pass does not also declare a
                        // read. Clear is the explicit discard form.
                        const TextureVersion &previous =
                            textures_[texture->resource].versions[texture->version - 1];
                        if (use.attachment_op == RenderGraphAttachmentOp::Load &&
                            !previous.imported && !previous.producer.has_value())
                        {
                            result.diagnostics.push_back(
                                {RenderGraphDiagnosticCode::MissingProducer,
                                 "A render graph attachment loads an unproduced texture version."});
                        }
                        add_producer_edge(previous.producer, pass, use, true);
                    }
                }
                else if (const auto *buffer = std::get_if<GraphBufferHandle>(&use.handle))
                {
                    if (!IsValidBuffer(*buffer))
                    {
                        result.diagnostics.push_back(
                            {RenderGraphDiagnosticCode::InvalidHandle,
                             "A render graph pass contains an invalid buffer handle."});
                        continue;
                    }
                    const BufferVersion &version = buffers_[buffer->resource].versions[buffer->version];
                    if (const auto &desc = buffers_[buffer->resource].description; desc)
                    {
                        const auto required = indirect_usage ? graphics::BufferUsage::Indirect
                            : use.usage == RenderGraphUsage::VertexInput ? graphics::BufferUsage::Vertex
                            : use.usage == RenderGraphUsage::IndexInput ? graphics::BufferUsage::Index : graphics::BufferUsage::None;
                        if (!graphics::SupportsBufferUsage(*desc, required))
                            result.diagnostics.push_back({RenderGraphDiagnosticCode::InvalidUsage,
                                "Buffer description does not permit its declared input usage.", pass, {}, "uses.usage"});
                    }
                    if (use.access == RenderGraphAccess::Read && !version.imported &&
                        !version.producer.has_value())
                    {
                        result.diagnostics.push_back(
                            {RenderGraphDiagnosticCode::MissingProducer,
                             "A render graph buffer is read without an imported or produced version."});
                    }
                    if (use.access == RenderGraphAccess::Read)
                    {
                        add_producer_edge(version.producer, pass, use);
                    }
                    else if (use.attachment_op != RenderGraphAttachmentOp::Clear &&
                             buffer->version > 0)
                    {
                        const BufferVersion &previous =
                            buffers_[buffer->resource].versions[buffer->version - 1];
                        add_producer_edge(previous.producer, pass, use, true);
                    }
                }
                else
                {
                    const auto *acceleration_structure =
                        std::get_if<GraphAccelerationStructureHandle>(&use.handle);
                    if (acceleration_structure == nullptr ||
                        !IsValidAccelerationStructure(*acceleration_structure))
                    {
                        result.diagnostics.push_back(
                            {RenderGraphDiagnosticCode::InvalidHandle,
                             "A render graph pass contains an invalid acceleration structure handle."});
                        continue;
                    }
                    const AccelerationStructureVersion &version =
                        acceleration_structures_[acceleration_structure->resource]
                            .versions[acceleration_structure->version];
                    if (use.access == RenderGraphAccess::Read && !version.imported &&
                        !version.producer.has_value())
                    {
                        result.diagnostics.push_back(
                            {RenderGraphDiagnosticCode::MissingProducer,
                             "A render graph acceleration structure is read without an imported or produced version."});
                    }
                    if (use.access == RenderGraphAccess::Read)
                    {
                        add_producer_edge(version.producer, pass, use);
                    }
                    else if (acceleration_structure->version > 0)
                    {
                        const AccelerationStructureVersion &previous =
                            acceleration_structures_[acceleration_structure->resource]
                                .versions[acceleration_structure->version - 1];
                        add_producer_edge(previous.producer, pass, use, true);
                    }
                }
            }
            for (const GraphPassId dependency : record.explicit_dependencies)
            {
                if (!IsValidPass(dependency))
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::InvalidDependency,
                         "A render graph pass contains an invalid explicit dependency."});
                    continue;
                }
                if (!passes_[ToIndex(dependency)].desc.enabled && record.desc.enabled)
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::ConditionalDependency,
                         "An enabled render graph pass depends on a disabled conditional pass."});
                }
                add_edge(ToIndex(dependency), pass_index,
                         RenderGraphDependencyKind::SuccessPrerequisite,
                         std::nullopt, "depends_on");
            }
        }

        const auto add_export_dependency = [&](const ExportRecord &export_record) {
            if (const auto *texture = std::get_if<GraphTextureHandle>(&export_record.handle))
            {
                if (!IsValidTexture(*texture))
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::InvalidHandle,
                         "A render graph export contains an invalid texture handle."});
                    return;
                }
                const TextureVersion &version = textures_[texture->resource].versions[texture->version];
                if (!version.imported && !version.producer.has_value())
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::MissingProducer,
                         "Export '" + export_record.name + "' has no imported or produced version.",
                         std::nullopt, textures_[texture->resource].name, "exports"});
                }
                if (version.producer.has_value() &&
                    !passes_[ToIndex(*version.producer)].desc.enabled)
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::ConditionalDependency,
                         "A render graph export depends on a disabled conditional producer."});
                }
            }
            else if (const auto *buffer = std::get_if<GraphBufferHandle>(&export_record.handle))
            {
                if (!IsValidBuffer(*buffer))
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::InvalidHandle,
                         "A render graph export contains an invalid buffer handle."});
                    return;
                }
                const BufferVersion &version = buffers_[buffer->resource].versions[buffer->version];
                if (!version.imported && !version.producer.has_value())
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::MissingProducer,
                         "Export '" + export_record.name + "' has no imported or produced version.",
                         std::nullopt, buffers_[buffer->resource].name, "exports"});
                }
                if (version.producer.has_value() &&
                    !passes_[ToIndex(*version.producer)].desc.enabled)
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::ConditionalDependency,
                         "A render graph export depends on a disabled conditional producer."});
                }
            }
            else
            {
                const auto *acceleration_structure =
                    std::get_if<GraphAccelerationStructureHandle>(&export_record.handle);
                if (acceleration_structure == nullptr ||
                    !IsValidAccelerationStructure(*acceleration_structure))
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::InvalidHandle,
                         "A render graph export contains an invalid acceleration structure handle."});
                    return;
                }
                const AccelerationStructureVersion &version =
                    acceleration_structures_[acceleration_structure->resource]
                        .versions[acceleration_structure->version];
                if (version.producer.has_value() &&
                    !passes_[ToIndex(*version.producer)].desc.enabled)
                {
                    result.diagnostics.push_back(
                        {RenderGraphDiagnosticCode::ConditionalDependency,
                         "A render graph export depends on a disabled conditional producer."});
                }
            }
        };
        for (const ExportRecord &export_record : exports_)
        {
            add_export_dependency(export_record);
        }

        for (std::vector<std::size_t> &outgoing : edges)
        {
            std::sort(outgoing.begin(), outgoing.end());
            outgoing.erase(std::unique(outgoing.begin(), outgoing.end()), outgoing.end());
        }
        for (std::vector<std::size_t> &incoming : reverse_edges)
        {
            std::sort(incoming.begin(), incoming.end());
            incoming.erase(std::unique(incoming.begin(), incoming.end()), incoming.end());
        }

        std::vector<std::size_t> indegree(pass_count, 0);
        for (std::size_t producer = 0; producer < pass_count; ++producer)
        {
            if (!passes_[producer].desc.enabled)
            {
                continue;
            }
            for (const std::size_t consumer : edges[producer])
            {
                if (passes_[consumer].desc.enabled)
                {
                    ++indegree[consumer];
                }
            }
        }

        std::priority_queue<std::size_t, std::vector<std::size_t>, std::greater<>> ready;
        for (std::size_t pass_index = 0; pass_index < pass_count; ++pass_index)
        {
            if (passes_[pass_index].desc.enabled && indegree[pass_index] == 0)
            {
                ready.push(pass_index);
            }
        }
        std::vector<std::size_t> topological_order;
        while (!ready.empty())
        {
            const std::size_t pass_index = ready.top();
            ready.pop();
            topological_order.push_back(pass_index);
            for (const std::size_t consumer : edges[pass_index])
            {
                if (passes_[consumer].desc.enabled && --indegree[consumer] == 0)
                {
                    ready.push(consumer);
                }
            }
        }
        std::vector<bool> in_topological_order(pass_count, false);
        for (const std::size_t pass_index : topological_order)
        {
            in_topological_order[pass_index] = true;
        }
        for (std::size_t pass_index = 0; pass_index < pass_count; ++pass_index)
        {
            if (passes_[pass_index].desc.enabled && !in_topological_order[pass_index])
            {
                result.diagnostics.push_back(
                    {RenderGraphDiagnosticCode::Cycle,
                     "Render graph compilation found a cycle involving pass '" +
                         passes_[pass_index].desc.name + "'."});
            }
        }

        if (!result.diagnostics.empty())
        {
            return result;
        }

        std::vector<bool> live(pass_count, false);
        std::queue<std::size_t> pending_roots;
        for (std::size_t pass_index = 0; pass_index < pass_count; ++pass_index)
        {
            if (passes_[pass_index].desc.enabled && passes_[pass_index].desc.side_effect)
            {
                pending_roots.push(pass_index);
            }
        }
        for (const ExportRecord &export_record : exports_)
        {
            std::optional<GraphPassId> producer;
            if (const auto *texture = std::get_if<GraphTextureHandle>(&export_record.handle))
            {
                if (IsValidTexture(*texture))
                {
                    producer = textures_[texture->resource].versions[texture->version].producer;
                }
            }
            else if (const auto *buffer = std::get_if<GraphBufferHandle>(&export_record.handle))
            {
                if (IsValidBuffer(*buffer))
                {
                    producer = buffers_[buffer->resource].versions[buffer->version].producer;
                }
            }
            else
            {
                const auto *acceleration_structure =
                    std::get_if<GraphAccelerationStructureHandle>(&export_record.handle);
                if (acceleration_structure != nullptr &&
                    IsValidAccelerationStructure(*acceleration_structure))
                {
                    producer = acceleration_structures_[acceleration_structure->resource]
                                   .versions[acceleration_structure->version]
                                   .producer;
                }
            }
            if (producer.has_value() && passes_[ToIndex(*producer)].desc.enabled)
            {
                pending_roots.push(ToIndex(*producer));
            }
        }
        while (!pending_roots.empty())
        {
            const std::size_t pass_index = pending_roots.front();
            pending_roots.pop();
            if (live[pass_index])
            {
                continue;
            }
            live[pass_index] = true;
            for (const std::size_t producer : reverse_edges[pass_index])
            {
                if (passes_[producer].desc.enabled)
                {
                    pending_roots.push(producer);
                }
            }
        }

        // Physical ordering constrains only content-live work; it never revives
        // a discarded producer just because both versions share storage.
        const auto resource_index = [](const RenderGraphResourceHandle &handle) {
            return std::visit([](const auto &value) { return value.resource; }, handle);
        };
        const auto resource_version = [](const RenderGraphResourceHandle &handle) {
            return std::visit([](const auto &value) { return value.version; }, handle);
        };
        for (std::size_t writer = 0; writer < pass_count; ++writer)
        {
            if (!live[writer]) continue;
            for (const auto &write : passes_[writer].uses)
            {
                if (write.access != RenderGraphAccess::Write) continue;
                for (std::size_t prior = 0; prior < pass_count; ++prior)
                {
                    if (!live[prior] || prior == writer) continue;
                    for (const auto &use : passes_[prior].uses)
                    {
                        if (use.handle.index() != write.handle.index() ||
                            resource_index(use.handle) != resource_index(write.handle) ||
                            resource_version(use.handle) >= resource_version(write.handle))
                            continue;
                        add_edge(prior, writer, RenderGraphDependencyKind::StorageOrder,
                                 use.handle, "storage.previous_version");
                    }
                }
            }
        }
        indegree.assign(pass_count, 0);
        for (std::size_t producer = 0; producer < pass_count; ++producer)
        {
            auto &outgoing = edges[producer];
            std::sort(outgoing.begin(), outgoing.end());
            outgoing.erase(std::unique(outgoing.begin(), outgoing.end()), outgoing.end());
            if (!live[producer]) continue;
            for (auto consumer : outgoing)
                if (live[consumer]) ++indegree[consumer];
        }
        topological_order.clear();
        for (std::size_t index = 0; index < pass_count; ++index)
            if (live[index] && indegree[index] == 0) ready.push(index);
        while (!ready.empty())
        {
            const auto index = ready.top();
            ready.pop();
            topological_order.push_back(index);
            for (auto consumer : edges[index])
                if (live[consumer] && --indegree[consumer] == 0) ready.push(consumer);
        }
        if (topological_order.size() != static_cast<std::size_t>(std::count(live.begin(), live.end(), true)))
        {
            for (std::size_t index = 0; index < pass_count; ++index)
                if (live[index] && indegree[index] != 0)
                {
                    const auto witness = std::find_if(dependency_records.begin(), dependency_records.end(),
                        [&](const auto &edge) {
                            return edge.consumer == index && indegree[edge.producer] != 0 &&
                                edge.kind == RenderGraphDependencyKind::StorageOrder && edge.resource;
                        });
                    std::string name;
                    if (witness != dependency_records.end())
                        name = std::visit([&](const auto &handle) -> std::string {
                            using T = std::decay_t<decltype(handle)>;
                            if constexpr (std::is_same_v<T, GraphTextureHandle>) return textures_[handle.resource].name;
                            else if constexpr (std::is_same_v<T, GraphBufferHandle>) return buffers_[handle.resource].name;
                            else return acceleration_structures_[handle.resource].name;
                        }, *witness->resource);
                    result.diagnostics.push_back({RenderGraphDiagnosticCode::Cycle,
                        "Physical storage ordering conflicts at pass '" + passes_[index].desc.name +
                            "' for resource '" + name + "'.",
                        GraphPassId{graph_id_, static_cast<uint32_t>(index)}, name, "storage"});
                }
            return result;
        }

        std::vector<CompiledRenderGraph::Pass> compiled_passes;
        compiled_passes.reserve(topological_order.size());
        std::vector<std::size_t> live_order(pass_count, std::numeric_limits<std::size_t>::max());
        for (const std::size_t pass_index : topological_order)
        {
            if (!live[pass_index])
            {
                continue;
            }
            live_order[pass_index] = compiled_passes.size();
            const PassRecord &record = passes_[pass_index];
            compiled_passes.push_back(
                {GraphPassId{graph_id_, static_cast<uint32_t>(pass_index)}, record.desc.name,
                 pass_index, record.uses, record.desc.condition, record.desc.owner,
                 record.desc.terminal, record.desc.user_key, record.desc.failure_policy, 0, 0,
                 {}, record.desc.retained_external_reads});
        }

        for (const auto &dependency : dependency_records)
        {
            if (!live[dependency.producer] || !live[dependency.consumer]) continue;
            compiled_passes[live_order[dependency.consumer]].dependencies.push_back({
                GraphPassId{graph_id_, static_cast<uint32_t>(dependency.producer)},
                live_order[dependency.producer], dependency.kind,
                dependency.resource, dependency.source_field});
        }

        std::vector<RenderGraphLifetimeInterval> lifetimes;
        std::map<LifetimeKey, std::size_t> lifetime_indices;
        const auto resource_name = [&](const RenderGraphResourceHandle &handle) -> const std::string & {
            if (const auto *texture = std::get_if<GraphTextureHandle>(&handle))
            {
                return textures_[texture->resource].name;
            }
            if (const auto *buffer = std::get_if<GraphBufferHandle>(&handle))
            {
                return buffers_[buffer->resource].name;
            }
            return acceleration_structures_[std::get<GraphAccelerationStructureHandle>(handle)
                                                .resource]
                .name;
        };
        const auto lifetime_key = [](const RenderGraphResourceHandle &handle) {
            if (const auto *texture = std::get_if<GraphTextureHandle>(&handle))
            {
                return LifetimeKey{0, texture->resource, texture->version};
            }
            if (const auto *buffer = std::get_if<GraphBufferHandle>(&handle))
            {
                return LifetimeKey{1, buffer->resource, buffer->version};
            }
            const GraphAccelerationStructureHandle acceleration_structure =
                std::get<GraphAccelerationStructureHandle>(handle);
            return LifetimeKey{2, acceleration_structure.resource,
                               acceleration_structure.version};
        };
        const auto record_lifetime = [&](const RenderGraphResourceHandle &handle,
                                         std::size_t pass_index) {
            const LifetimeKey key = lifetime_key(handle);
            const auto [iterator, inserted] = lifetime_indices.emplace(key, lifetimes.size());
            if (inserted)
            {
                lifetimes.push_back({handle, resource_name(handle), pass_index, pass_index});
            }
            else
            {
                RenderGraphLifetimeInterval &lifetime = lifetimes[iterator->second];
                lifetime.first_use = std::min(lifetime.first_use, pass_index);
                lifetime.last_use = std::max(lifetime.last_use, pass_index);
            }
        };
        for (const CompiledRenderGraph::Pass &pass : compiled_passes)
        {
            const std::size_t execution_index = live_order[pass.id.index];
            for (const RenderGraphResourceUse &use : pass.uses)
            {
                record_lifetime(use.handle, execution_index);
            }
        }
        if (!compiled_passes.empty())
        {
            for (const ExportRecord &export_record : exports_)
            {
                const LifetimeKey key = lifetime_key(export_record.handle);
                const auto iterator = lifetime_indices.find(key);
                if (iterator != lifetime_indices.end())
                {
                    lifetimes[iterator->second].last_use = compiled_passes.size() - 1;
                }
            }
        }

        // The physical state owner elides requirements against actual state.
        // Logical versions and overlapping scopes cannot prove a barrier redundant.
        std::vector<RenderGraphTransitionIntent> transitions;
        for (auto &pass : compiled_passes)
        {
            pass.transition_offset = transitions.size();
            for (const auto &use : pass.uses)
            {
                if (use.usage != RenderGraphUsage::Undefined)
                    transitions.push_back({use.handle, resource_name(use.handle),
                        live_order[pass.id.index], use.usage, use.scope, use.stage});
            }
            pass.transition_count = transitions.size() - pass.transition_offset;
        }

        // Every declared transient that a live pass actually touches, with the
        // window it is needed for. A transient nothing reachable uses is not
        // planned and needs no physical resource.
        std::vector<CompiledRenderGraph::TransientResource> transients;
        for (std::size_t resource_index = 0; resource_index < textures_.size(); ++resource_index)
        {
            const TextureRecord &record = textures_[resource_index];
            if (!record.transient_key.has_value())
            {
                continue;
            }
            std::size_t first_use = std::numeric_limits<std::size_t>::max();
            std::size_t last_use = 0;
            bool used = false;
            for (const CompiledRenderGraph::Pass &pass : compiled_passes)
            {
                const std::size_t execution_index = live_order[pass.id.index];
                for (const RenderGraphResourceUse &use : pass.uses)
                {
                    const auto *texture = std::get_if<GraphTextureHandle>(&use.handle);
                    if (texture == nullptr || texture->resource != resource_index)
                    {
                        continue;
                    }
                    first_use = std::min(first_use, execution_index);
                    last_use = std::max(last_use, execution_index);
                    used = true;
                }
            }
            if (used)
            {
                transients.push_back(
                    {*record.transient_key, record.name, first_use, last_use});
            }
        }

        std::vector<CompiledRenderGraph::Resource> resources;
        const auto used = [&](std::size_t kind, uint32_t index) {
            return std::any_of(compiled_passes.begin(), compiled_passes.end(), [&](const auto &pass) {
                return std::any_of(pass.uses.begin(), pass.uses.end(), [&](const auto &use) {
                    return use.handle.index() == kind && resource_index(use.handle) == index;
                });
            });
        };
        for (uint32_t index = 0; index < textures_.size(); ++index)
            if (used(0, index)) resources.push_back({GraphTextureHandle{graph_id_, index, 0},
                textures_[index].name, textures_[index].lifetime, textures_[index].description,
                std::nullopt, textures_[index].frame_extent, textures_[index].frame_extent_shift});
        for (uint32_t index = 0; index < buffers_.size(); ++index)
            if (used(1, index)) resources.push_back({GraphBufferHandle{graph_id_, index, 0},
                buffers_[index].name, buffers_[index].lifetime, std::nullopt, buffers_[index].description});
        for (uint32_t index = 0; index < acceleration_structures_.size(); ++index)
            if (used(2, index)) resources.push_back({GraphAccelerationStructureHandle{graph_id_, index, 0},
                acceleration_structures_[index].name, acceleration_structures_[index].lifetime});

        auto catalog = std::make_shared<RenderGraphObservationCatalog>();
        catalog->generation = graph_id_;
        for (uint32_t index = 0; index < passes_.size(); ++index)
        {
            auto pass = DescribeGraphPass(passes_[index].desc, index + 1);
            pass.live = live[index];
            if (live[index]) pass.execution_index = live_order[index];
            for (const auto &use : passes_[index].uses)
                pass.uses.push_back({std::visit([&](auto h) {
                    return GraphResourceId(static_cast<uint32_t>(use.handle.index()), h.resource, h.version);
                }, use.handle), use.access, use.usage, use.stage, use.scope, use.attachment_op});
            for (const auto &dependency : dependency_records)
                if (dependency.consumer == index)
                    pass.dependencies.push_back({static_cast<uint32_t>(dependency.producer + 1),
                        dependency.kind, dependency.resource ? std::visit([&](auto h) {
                            return GraphResourceId(static_cast<uint32_t>(dependency.resource->index()), h.resource, h.version);
                        }, *dependency.resource) : std::string{}, dependency.source_field});
            if (live[index])
                for (const auto &intent : transitions)
                    if (intent.pass_index == live_order[index])
                        pass.transitions.push_back({std::visit([&](auto h) {
                            return GraphResourceId(static_cast<uint32_t>(intent.handle.index()), h.resource, h.version);
                        }, intent.handle), RenderGraphAccess::Read, intent.usage, intent.stage, intent.scope});
            catalog->passes.push_back(std::move(pass));
        }
        for (const auto &pass : compiled_passes) catalog->execution_order.push_back(pass.id.index + 1);
        const auto append_resources = [&](const auto &records, uint32_t kind) {
            for (uint32_t index = 0; index < records.size(); ++index)
                for (uint32_t version = 0; version < records[index].versions.size(); ++version)
                {
                    const auto &record = records[index];
                    const auto &value = record.versions[version];
                    GraphObservationResource resource;
                    resource.id = GraphResourceId(kind, index, version);
                    resource.kind = kind; resource.resource = index; resource.version = version;
                    resource.name = record.name; resource.lifetime = record.lifetime;
                    resource.imported = value.imported;
                    if (value.producer) resource.producer_token = value.producer->index + 1;
                    if constexpr (requires { record.frame_extent; })
                    { resource.texture = record.description; resource.frame_extent = record.frame_extent; resource.frame_extent_shift = record.frame_extent_shift; }
                    else if constexpr (requires { record.description; }) resource.buffer = record.description;
                    for (const auto &interval : lifetimes)
                        if (interval.handle.index() == kind && resource_index(interval.handle) == index &&
                            std::visit([](auto h) { return h.version; }, interval.handle) == version)
                        { resource.first_use = interval.first_use; resource.last_use = interval.last_use; }
                    for (const auto &output : exports_)
                        if (output.handle.index() == kind && resource_index(output.handle) == index &&
                            std::visit([](auto h) { return h.version; }, output.handle) == version)
                            resource.exports.push_back(output.name);
                    catalog->resources.push_back(std::move(resource));
                }
        };
        append_resources(textures_, 0);
        append_resources(buffers_, 1);
        append_resources(acceleration_structures_, 2);
        FinalizeObservationCatalog(*catalog);

        result.graph = CompiledRenderGraph::Create(graph_id_, std::move(compiled_passes),
                                                   std::move(lifetimes), std::move(transitions),
                                                   std::move(transients), std::move(resources), std::move(catalog));
        return result;
    }
}
