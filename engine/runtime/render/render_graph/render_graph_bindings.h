#ifndef KPENGINE_RUNTIME_RENDER_RENDER_GRAPH_BINDINGS_H
#define KPENGINE_RUNTIME_RENDER_RENDER_GRAPH_BINDINGS_H

#include <span>
#include <string>
#include <variant>
#include <vector>
#include <unordered_map>

#include "graphics/backend/common/api.h"
#include "graphics/backend/common/command_recorder.h"
#include "../render_pass_declaration.h"
#include "../render_target.h"

namespace kpengine::render
{
    struct RenderGraphPhysicalResource
    {
        RenderFrameGraphResourceHandle logical;
        RenderFrameResourceRole role = RenderFrameResourceRole::SceneColor;
        std::variant<RenderTarget *, std::vector<graphics::BufferHandle>,
                     std::vector<graphics::AccelerationStructureHandle>> physical;
        std::vector<graphics::TextureHandle> color_textures;
        graphics::TextureHandle sampled_depth;
        std::optional<graphics::RenderTargetDesc> texture_description;
        graphics::RenderTargetHandle target_handle;
    };

    class RenderGraphBindings
    {
    public:
        bool AddTexture(RenderFrameGraphResourceHandle logical, RenderFrameResourceRole role,
                        RenderTarget *target, std::string &error);
        bool AddBuffers(RenderFrameGraphResourceHandle logical, RenderFrameResourceRole role,
                        std::span<const graphics::BufferHandle> buffers, std::string &error);
        bool AddAccelerationStructures(
            RenderFrameGraphResourceHandle logical, RenderFrameResourceRole role,
            std::span<const graphics::AccelerationStructureHandle> structures,
            std::string &error);
        bool Validate(const CompiledRenderFramePlan &plan, std::string &error) const;
        bool Validate(const CompiledRenderGraph &plan, std::string &error) const;
        bool ApplyPassTransitions(const CompiledRenderGraph &plan,
                                  const CompiledRenderGraph::Pass &pass,
                                  graphics::CommandRecorder &recorder,
                                  std::string &error) const;
        RenderTarget *ResolveWriteAttachment(const CompiledRenderGraph::Pass &pass) const;

        RenderTarget *ResolveTexture(GraphTextureHandle handle) const noexcept;
        std::span<const graphics::BufferHandle> ResolveBuffers(GraphBufferHandle handle) const noexcept;
        std::span<const graphics::AccelerationStructureHandle> ResolveAccelerationStructures(
            GraphAccelerationStructureHandle handle) const noexcept;
        const std::vector<RenderGraphPhysicalResource> &Resources() const noexcept { return resources_; }
        void Clear() noexcept { resources_.clear(); logical_indices_.clear(); validated_graph_id_.reset(); }

    private:
        struct LogicalKey
        {
            uint64_t graph_id;
            uint32_t resource, version;
            size_t kind;
            friend bool operator==(const LogicalKey &, const LogicalKey &) = default;
        };
        struct LogicalHash
        {
            size_t operator()(const LogicalKey &key) const noexcept
            {
                return std::hash<uint64_t>{}(key.graph_id) ^ (size_t(key.resource) * 0x9e3779b1u) ^
                       (size_t(key.version) * 0x85ebca77u) ^ key.kind;
            }
        };
        static LogicalKey LogicalIdentity(const RenderFrameGraphResourceHandle &) noexcept;
        bool Add(RenderGraphPhysicalResource resource, std::string &error);
        std::unordered_map<LogicalKey, size_t, LogicalHash> logical_indices_;
        std::vector<RenderGraphPhysicalResource> resources_;
        mutable std::optional<uint64_t> validated_graph_id_;
        struct Certificate
        {
            uint64_t graph_id = 0;
            std::vector<RenderGraphPhysicalResource> resources;
        };
        mutable std::vector<Certificate> certificates_;
        mutable std::size_t next_certificate_ = 0;
    };
}

#endif
