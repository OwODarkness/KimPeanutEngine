#ifndef KPENGINE_RUNTIME_RENDER_RENDER_GRAPH_RENDER_GRAPH_H
#define KPENGINE_RUNTIME_RENDER_RENDER_GRAPH_RENDER_GRAPH_H

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>
#include <utility>

#include "graphics/backend/common/render_target.h"
#include "graphics/backend/common/buffer_types.h"
#include "render_graph_observation_types.h"

namespace kpengine::render
{
    struct RenderGraphObservationCatalog;
    struct GraphTextureHandle
    {
        static constexpr uint32_t InvalidIndex = std::numeric_limits<uint32_t>::max();

        uint64_t graph_id = 0;
        uint32_t resource = InvalidIndex;
        uint32_t version = InvalidIndex;

        bool IsValid() const noexcept
        {
            return graph_id != 0 && resource != InvalidIndex && version != InvalidIndex;
        }

        friend bool operator==(const GraphTextureHandle &, const GraphTextureHandle &) = default;
    };

    struct GraphBufferHandle
    {
        static constexpr uint32_t InvalidIndex = std::numeric_limits<uint32_t>::max();

        uint64_t graph_id = 0;
        uint32_t resource = InvalidIndex;
        uint32_t version = InvalidIndex;

        bool IsValid() const noexcept
        {
            return graph_id != 0 && resource != InvalidIndex && version != InvalidIndex;
        }

        friend bool operator==(const GraphBufferHandle &, const GraphBufferHandle &) = default;
    };

    struct GraphAccelerationStructureHandle
    {
        static constexpr uint32_t InvalidIndex = std::numeric_limits<uint32_t>::max();

        uint64_t graph_id = 0;
        uint32_t resource = InvalidIndex;
        uint32_t version = InvalidIndex;

        bool IsValid() const noexcept
        {
            return graph_id != 0 && resource != InvalidIndex && version != InvalidIndex;
        }

        friend bool operator==(const GraphAccelerationStructureHandle &,
                               const GraphAccelerationStructureHandle &) = default;
    };

    struct GraphPassId
    {
        static constexpr uint32_t InvalidIndex = std::numeric_limits<uint32_t>::max();

        uint64_t graph_id = 0;
        uint32_t index = InvalidIndex;

        bool IsValid() const noexcept
        {
            return graph_id != 0 && index != InvalidIndex;
        }

        friend bool operator==(const GraphPassId &, const GraphPassId &) = default;
    };

    enum class RenderGraphResourceLifetime : uint8_t
    {
        Imported,
        Transient,
    };

    enum class RenderGraphAccess : uint8_t
    {
        Read,
        Write,
    };

    // Portable state a use requires, never a native layout. The backend resolves
    // the state a resource is currently in and translates the difference.
    enum class RenderGraphUsage : uint8_t
    {
        Undefined,
        Sampled,
        ColorAttachment,
        DepthAttachment,
        TransferSource,
        TransferDestination,
        AccelerationStructureBuildInput,
        AccelerationStructureBuildOutput,
        AccelerationStructureRead,
        StorageRead,
        StorageWrite,
        Present,
        IndirectArguments,
        VertexInput,
        IndexInput,
    };

    // Portable shader-stage intent. The backend maps it to native stages.
    enum class RenderGraphStage : uint8_t
    {
        None,
        FragmentShader,
        ComputeShader,
        RayTracingShader,
        Transfer,
        VertexShader,
        DrawIndirect,
        VertexInput,
    };

    // What an attachment use does to its contents. Load and Clear are the
    // authored intent. The renderer executor honors explicit operations on
    // single-color targets. None uses the target's configured load operation.
    enum class RenderGraphAttachmentOp : uint8_t
    {
        None,
        Load,
        Clear,
    };

    // Whole-resource today. The fields are retained so mip and layer tracking can
    // be added later without replacing the handle types.
    struct RenderGraphResourceRange
    {
        static constexpr uint32_t AllRemaining = std::numeric_limits<uint32_t>::max();

        uint32_t base_mip_level = 0;
        uint32_t mip_level_count = AllRemaining;
        uint32_t base_array_layer = 0;
        uint32_t array_layer_count = AllRemaining;

        // True when the range covers the whole resource, which is the only shape
        // the graph currently produces or consumes.
        bool IsWholeResource() const noexcept
        {
            return base_mip_level == 0 && mip_level_count == AllRemaining &&
                   base_array_layer == 0 && array_layer_count == AllRemaining;
        }

        friend bool operator==(const RenderGraphResourceRange &,
                               const RenderGraphResourceRange &) = default;
    };

    enum class RenderGraphPassCondition : uint8_t
    {
        Always,
        Optional,
    };

    enum class RenderGraphPassFailurePolicy : uint8_t
    {
        Optional,
        Required,
    };

    enum class RenderGraphPassOwner : uint8_t
    {
        Renderer,
        External,
    };

    enum class RenderGraphDiagnosticCode : uint8_t
    {
        InvalidDeclaration,
        InvalidHandle,
        MissingProducer,
        DuplicateName,
        DuplicateWrite,
        InvalidDependency,
        ConditionalDependency,
        Cycle,
        DuplicateExport,
        DuplicatePassKey,
        InvalidUsage,
    };

    struct RenderGraphPassDesc
    {
        std::string name;
        RenderGraphPassCondition condition = RenderGraphPassCondition::Always;
        bool enabled = true;
        bool side_effect = false;
        RenderGraphPassOwner owner = RenderGraphPassOwner::Renderer;
        bool terminal = false;
        // Caller-owned identity, such as the renderer's typed pass id. Authors
        // who need to dispatch or query by pass must set it, and enabled passes
        // must not share one; the graph never interprets the value.
        std::optional<uint64_t> user_key;
        RenderGraphPassFailurePolicy failure_policy =
            RenderGraphPassFailurePolicy::Required;
        bool retained_external_reads = false;
        RenderGraphPassMetadata observation;
    };

    struct RenderGraphDiagnostic
    {
        RenderGraphDiagnosticCode code = RenderGraphDiagnosticCode::InvalidDeclaration;
        std::string message;
        std::optional<GraphPassId> pass;
        std::string resource_name;
        std::string source_field;
    };

    using RenderGraphResourceHandle =
        std::variant<GraphTextureHandle, GraphBufferHandle, GraphAccelerationStructureHandle>;

    enum class RenderGraphDependencyKind : uint8_t
    {
        ContentRead,
        PreservingWrite,
        SuccessPrerequisite,
        StorageOrder,
    };

    struct RenderGraphDependency
    {
        GraphPassId producer;
        std::size_t producer_index = 0;
        RenderGraphDependencyKind kind = RenderGraphDependencyKind::ContentRead;
        std::optional<RenderGraphResourceHandle> resource;
        std::string source_field;

        bool RequiresSuccess() const noexcept
        {
            return kind != RenderGraphDependencyKind::StorageOrder;
        }
    };

    // Which attachments of a composite target a use touches. A logical resource
    // can cover several physical images -- the G-buffer has several colour
    // attachments plus depth -- and a pass usually touches a subset. Declaring
    // the whole target when only one attachment is read is how a plan comes to
    // schedule transitions it does not need, and to hide a read it does.
    struct RenderGraphAttachmentScope
    {
        // True for a use that covers the whole target, which is what a logical
        // resource means on its own.
        bool all = true;
        // Bit n addresses colour attachment n.
        uint32_t color_mask = 0;
        bool depth = false;

        static RenderGraphAttachmentScope Whole() noexcept { return {}; }
        static RenderGraphAttachmentScope Colors(uint32_t mask,
                                                 bool with_depth = false) noexcept
        {
            return {false, mask, with_depth};
        }

        friend bool operator==(const RenderGraphAttachmentScope &,
                               const RenderGraphAttachmentScope &) = default;
    };

    struct RenderGraphResourceUse
    {
        RenderGraphResourceHandle handle;
        RenderGraphAccess access = RenderGraphAccess::Read;
        RenderGraphUsage usage = RenderGraphUsage::Undefined;
        RenderGraphAttachmentOp attachment_op = RenderGraphAttachmentOp::None;
        RenderGraphResourceRange range{};
        RenderGraphAttachmentScope scope{};
        RenderGraphStage stage = RenderGraphStage::None;
    };

    // One requirement that a pass places on a resource's state: at this pass the
    // resource version must be in this usage. It deliberately carries no
    // from-state, because the backend owns what the resource is currently in.
    struct RenderGraphTransitionIntent
    {
        RenderGraphResourceHandle handle;
        std::string resource_name;
        // Index into the compiled execution order, i.e. the pass that requires it.
        std::size_t pass_index = 0;
        RenderGraphUsage usage = RenderGraphUsage::Undefined;
        // The attachments the requirement covers, so a backend moves only those.
        RenderGraphAttachmentScope scope{};
        RenderGraphStage stage = RenderGraphStage::None;
    };

    struct RenderGraphLifetimeInterval
    {
        RenderGraphResourceHandle handle;
        std::string resource_name;
        std::size_t first_use = 0;
        std::size_t last_use = 0;
    };

    struct RenderGraphCompileResult;

    class CompiledRenderGraph final
    {
    public:
        struct Resource
        {
            RenderGraphResourceHandle handle;
            std::string name;
            RenderGraphResourceLifetime lifetime = RenderGraphResourceLifetime::Imported;
            std::optional<graphics::RenderTargetDesc> texture;
            std::optional<graphics::BufferDesc> buffer;
            bool frame_extent = false;
            uint32_t frame_extent_shift = 0;
        };

        struct Pass
        {
            GraphPassId id;
            std::string name;
            std::size_t declaration_index = 0;
            std::vector<RenderGraphResourceUse> uses;
            RenderGraphPassCondition condition = RenderGraphPassCondition::Always;
            RenderGraphPassOwner owner = RenderGraphPassOwner::Renderer;
            bool terminal = false;
            std::optional<uint64_t> user_key;
            RenderGraphPassFailurePolicy failure_policy =
                RenderGraphPassFailurePolicy::Required;
            // This pass's slice of the plan's transition list, so a caller
            // holding one pass can apply exactly the requirements it introduces.
            std::size_t transition_offset = 0;
            std::size_t transition_count = 0;
            std::vector<RenderGraphDependency> dependencies;
            bool retained_external_reads = false;
        };

        const std::vector<Pass> &Passes() const noexcept { return passes_; }
        const std::vector<Resource> &Resources() const noexcept { return resources_; }
        const std::vector<RenderGraphLifetimeInterval> &Lifetimes() const noexcept
        {
            return lifetimes_;
        }
        // A resource the plan needs for a bounded stretch of it. The caller must
        // have a physical resource for each of these from its first use until
        // its last; the graph says which, and for how long, not what.
        struct TransientResource
        {
            uint64_t key = 0;
            std::string name;
            // Compiled execution indices, inclusive.
            std::size_t first_use = 0;
            std::size_t last_use = 0;
        };
        const std::vector<TransientResource> &Transients() const noexcept
        {
            return transients_;
        }

        // State requirements in compiled execution order. Each entry says a
        // resource version must be in that usage at that pass; the backend owns
        // what it is currently in and translates the difference.
        const std::vector<RenderGraphTransitionIntent> &Transitions() const noexcept
        {
            return transitions_;
        }
        uint64_t GraphId() const noexcept { return graph_id_; }

        static CompiledRenderGraph Create(
            uint64_t graph_id, std::vector<Pass> passes,
            std::vector<RenderGraphLifetimeInterval> lifetimes,
            std::vector<RenderGraphTransitionIntent> transitions,
            std::vector<TransientResource> transients, std::vector<Resource> resources = {},
            std::shared_ptr<const RenderGraphObservationCatalog> catalog = {});

        bool ContainsPass(GraphPassId id) const noexcept;
        const Pass *FindPass(GraphPassId id) const noexcept;
        std::shared_ptr<const RenderGraphObservationCatalog> ObservationCatalog() const;

    private:
        friend class RenderGraphBuilder;

        CompiledRenderGraph(uint64_t graph_id, std::vector<Pass> passes,
                            std::vector<RenderGraphLifetimeInterval> lifetimes,
                            std::vector<RenderGraphTransitionIntent> transitions,
                            std::vector<TransientResource> transients, std::vector<Resource> resources)
            : graph_id_(graph_id), passes_(std::move(passes)), lifetimes_(std::move(lifetimes)),
              transitions_(std::move(transitions)), transients_(std::move(transients)), resources_(std::move(resources))
        {
        }

        uint64_t graph_id_ = 0;
        std::vector<Pass> passes_;
        std::vector<RenderGraphLifetimeInterval> lifetimes_;
        std::vector<RenderGraphTransitionIntent> transitions_;
        std::vector<TransientResource> transients_;
        std::vector<Resource> resources_;
        mutable std::shared_ptr<const RenderGraphObservationCatalog> observation_catalog_;
    };

    struct RenderGraphCompileResult
    {
        std::optional<CompiledRenderGraph> graph;
        std::vector<RenderGraphDiagnostic> diagnostics;

        bool Succeeded() const noexcept { return graph.has_value() && diagnostics.empty(); }
    };

    class RenderGraphBuilder;
    class RenderGraphPassRef;

    class RenderGraphBuilder final
    {
    public:
        RenderGraphBuilder();

        // A resource the graph plans but does not own. A description key marks it
        // as one the caller must have a physical resource for, and the graph
        // never interprets the key: the caller maps it to whatever description
        // its provider needs. The graph's contribution is the lifetime, not the
        // description.
        GraphTextureHandle CreateTexture(std::string name,
                                         std::optional<uint64_t> transient_key = std::nullopt);
        GraphTextureHandle ImportTexture(std::string name);
        GraphBufferHandle CreateBuffer(std::string name);
        GraphBufferHandle ImportBuffer(std::string name);
        GraphAccelerationStructureHandle ImportAccelerationStructure(std::string name);
        bool DescribeTexture(GraphTextureHandle texture, graphics::RenderTargetDesc description,
                             bool frame_extent = false, uint32_t frame_extent_shift = 0);
        bool DescribeBuffer(GraphBufferHandle buffer, graphics::BufferDesc description);

        // Re-stamps the handle with the resource's current version, which is the
        // version later passes produce. The fluent pass methods use this so a
        // declaration does not have to thread versions by hand.
        GraphTextureHandle CurrentVersion(GraphTextureHandle texture) const noexcept;
        GraphBufferHandle CurrentVersion(GraphBufferHandle buffer) const noexcept;
        GraphAccelerationStructureHandle CurrentVersion(
            GraphAccelerationStructureHandle acceleration_structure) const noexcept;

        RenderGraphPassRef AddPass(RenderGraphPassDesc desc,
            std::source_location source = std::source_location::current());
        bool ReadTexture(GraphPassId pass, GraphTextureHandle texture,
                         RenderGraphUsage usage = RenderGraphUsage::Undefined,
                         RenderGraphAttachmentScope scope = {},
                         RenderGraphStage stage = RenderGraphStage::None);
        bool ReadBuffer(GraphPassId pass, GraphBufferHandle buffer,
                        RenderGraphUsage usage = RenderGraphUsage::Undefined,
                        RenderGraphStage stage = RenderGraphStage::None);
        bool ReadAccelerationStructure(
            GraphPassId pass, GraphAccelerationStructureHandle acceleration_structure,
            RenderGraphUsage usage = RenderGraphUsage::AccelerationStructureRead,
            RenderGraphStage stage = RenderGraphStage::RayTracingShader);
        std::optional<GraphAccelerationStructureHandle> WriteAccelerationStructure(
            GraphPassId pass, GraphAccelerationStructureHandle previous_version,
            RenderGraphUsage usage = RenderGraphUsage::AccelerationStructureBuildOutput);
        std::optional<GraphTextureHandle> WriteTexture(
            GraphPassId pass, GraphTextureHandle previous_version,
            RenderGraphUsage usage = RenderGraphUsage::Undefined,
            RenderGraphAttachmentOp attachment_op = RenderGraphAttachmentOp::None,
            RenderGraphAttachmentScope scope = {},
            RenderGraphStage stage = RenderGraphStage::None);
        std::optional<GraphBufferHandle> WriteBuffer(
            GraphPassId pass, GraphBufferHandle previous_version,
            RenderGraphUsage usage = RenderGraphUsage::Undefined,
            RenderGraphAttachmentOp attachment_op = RenderGraphAttachmentOp::None,
            RenderGraphStage stage = RenderGraphStage::None);
        bool AddDependency(GraphPassId pass, GraphPassId dependency);
        bool ExportTexture(GraphTextureHandle texture, std::string export_name);
        bool ExportBuffer(GraphBufferHandle buffer, std::string export_name);
        bool ExportAccelerationStructure(GraphAccelerationStructureHandle acceleration_structure,
                                         std::string export_name);

        RenderGraphCompileResult Compile() const;
        uint64_t GraphId() const noexcept { return graph_id_; }

    private:
        struct TextureVersion
        {
            std::optional<GraphPassId> producer;
            bool imported = false;
        };

        struct BufferVersion
        {
            std::optional<GraphPassId> producer;
            bool imported = false;
        };

        struct AccelerationStructureVersion
        {
            std::optional<GraphPassId> producer;
            bool imported = false;
        };

        struct TextureRecord
        {
            std::string name;
            RenderGraphResourceLifetime lifetime = RenderGraphResourceLifetime::Transient;
            std::optional<uint64_t> transient_key;
            std::vector<TextureVersion> versions;
            uint32_t latest_version = 0;
            std::optional<graphics::RenderTargetDesc> description;
            bool frame_extent = false;
            uint32_t frame_extent_shift = 0;
        };

        struct BufferRecord
        {
            std::string name;
            RenderGraphResourceLifetime lifetime = RenderGraphResourceLifetime::Transient;
            std::vector<BufferVersion> versions;
            uint32_t latest_version = 0;
            std::optional<graphics::BufferDesc> description;
        };

        struct AccelerationStructureRecord
        {
            std::string name;
            RenderGraphResourceLifetime lifetime = RenderGraphResourceLifetime::Imported;
            std::vector<AccelerationStructureVersion> versions;
            uint32_t latest_version = 0;
        };

        struct ExportRecord
        {
            RenderGraphResourceHandle handle;
            std::string name;
        };

        struct PassRecord
        {
            RenderGraphPassDesc desc;
            std::vector<RenderGraphResourceUse> uses;
            std::vector<GraphPassId> explicit_dependencies;
            std::vector<uint32_t> written_textures;
            std::vector<uint32_t> written_buffers;
            std::vector<uint32_t> written_acceleration_structures;
        };

        static uint64_t AllocateGraphId() noexcept;
        bool HasResourceName(const std::string &name) const noexcept;
        bool IsValidPass(GraphPassId pass) const noexcept;
        bool IsValidTexture(GraphTextureHandle texture) const noexcept;
        bool IsValidBuffer(GraphBufferHandle buffer) const noexcept;
        bool IsValidAccelerationStructure(
            GraphAccelerationStructureHandle acceleration_structure) const noexcept;
        void RecordDeclarationError(std::string message);

        uint64_t graph_id_ = 0;
        std::vector<TextureRecord> textures_;
        std::vector<BufferRecord> buffers_;
        std::vector<AccelerationStructureRecord> acceleration_structures_;
        std::vector<PassRecord> passes_;
        std::vector<ExportRecord> exports_;
        std::vector<std::string> declaration_errors_;
    };

    // One declared pass, returned by RenderGraphBuilder::AddPass. Reads and
    // writes chain onto it, so a pass and its resource flow are one statement:
    //
    //     graph.AddPass({"ToneMap", ...}).Read(scene_hdr).Write(scene_color);
    //
    // Read and Write act on the resource's *current* version rather than the
    // version stamped in the handle, so a write is visible to every later pass
    // without the caller threading versions. The reference borrows its builder
    // and must not outlive it.
    class RenderGraphPassRef final
    {
    public:
        RenderGraphPassRef() = default;

        RenderGraphPassRef &Read(GraphTextureHandle texture,
                                 RenderGraphUsage usage = RenderGraphUsage::Undefined,
                                 RenderGraphAttachmentScope scope = {},
                                 RenderGraphStage stage = RenderGraphStage::None);
        RenderGraphPassRef &Read(GraphBufferHandle buffer,
                                 RenderGraphUsage usage = RenderGraphUsage::Undefined,
                                 RenderGraphStage stage = RenderGraphStage::None);
        RenderGraphPassRef &Read(
            GraphAccelerationStructureHandle acceleration_structure,
            RenderGraphUsage usage = RenderGraphUsage::AccelerationStructureRead,
            RenderGraphStage stage = RenderGraphStage::RayTracingShader);
        RenderGraphPassRef &Write(GraphTextureHandle texture,
                                  RenderGraphUsage usage = RenderGraphUsage::Undefined,
                                  RenderGraphAttachmentOp attachment_op =
                                      RenderGraphAttachmentOp::None,
                                  RenderGraphAttachmentScope scope = {},
                                  RenderGraphStage stage = RenderGraphStage::None);
        RenderGraphPassRef &Write(GraphBufferHandle buffer,
                                  RenderGraphUsage usage = RenderGraphUsage::Undefined,
                                  RenderGraphAttachmentOp attachment_op =
                                      RenderGraphAttachmentOp::None,
                                  RenderGraphStage stage = RenderGraphStage::None);
        RenderGraphPassRef &Write(
            GraphAccelerationStructureHandle acceleration_structure,
            RenderGraphUsage usage = RenderGraphUsage::AccelerationStructureBuildOutput);
        RenderGraphPassRef &DependsOn(GraphPassId dependency);

        GraphPassId Id() const noexcept { return pass_; }
        bool IsValid() const noexcept { return pass_.IsValid(); }

        // Lets existing call sites that only need the identity keep taking a
        // GraphPassId.
        operator GraphPassId() const noexcept { return pass_; }

    private:
        friend class RenderGraphBuilder;

        RenderGraphPassRef(RenderGraphBuilder &builder, GraphPassId pass) noexcept
            : builder_(&builder), pass_(pass)
        {
        }

        RenderGraphBuilder *builder_ = nullptr;
        GraphPassId pass_;
    };
}

#endif
