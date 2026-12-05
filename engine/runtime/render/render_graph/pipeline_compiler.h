#pragma once

#include <functional>
#include <map>
#include <memory>
#include <set>
#include "data/pipeline_declaration.h"
#include "render_graph_executor.h"

namespace kpengine::render
{
    struct PipelinePortContract
    {
        data::PipelineResourceKind kind = data::PipelineResourceKind::Texture;
        RenderGraphUsage usage = RenderGraphUsage::Sampled;
        RenderGraphStage stage = RenderGraphStage::FragmentShader;
        RenderGraphAttachmentScope scope;
        bool optional = false;
        std::vector<TextureFormat> formats;
        std::vector<uint32_t> samples{1};
        std::vector<RenderGraphAttachmentOp> loads{RenderGraphAttachmentOp::Clear};
        std::optional<RenderFrameResourceRole> frame_role;
        std::optional<graphics::RenderTargetDesc> layout;
        std::string required_provider;
    };

    struct PipelineParameterContract
    {
        enum class Kind : uint8_t { Boolean, Integer, Number, String, Enum };
        enum class Impact : uint8_t { Unknown, RecordingOnly, History, Resources, Topology, ShaderSpecialization, SideEffects };
        Kind kind = Kind::Number;
        std::optional<data::PipelineParameter> default_value;
        std::optional<double> minimum, maximum;
        std::vector<std::string> values;
        Impact impact = Impact::Unknown;
    };

    struct PipelineInstanceBindings
    {
        std::string id;
        std::map<std::string, RenderGraphResourceHandle> inputs, outputs;
        std::map<std::string, data::PipelineParameter> parameters;
        std::vector<RenderGraphPortAlias> aliases;
    };

    using PipelineRecordCallback = std::function<bool(const RenderGraphPassContext &)>;

    struct NativePipelinePassContract
    {
        std::string type, owner;
        uint32_t version = 1;
        std::map<std::string, PipelinePortContract> inputs, outputs;
        std::map<std::string, PipelineParameterContract> parameters;
        std::vector<std::string> required_capabilities, tags;
        std::vector<GraphMetricDescriptor> metrics;
        bool side_effect = false, external = false, terminal = false;
        bool retained_external_reads = false;
        RenderGraphPassFailurePolicy failure_policy = RenderGraphPassFailurePolicy::Required;
        std::optional<uint64_t> native_key;
        uint32_t max_instances = 0;
        // Creation is explicit after validation; each closure owns its instance state.
        std::function<PipelineRecordCallback(const PipelineInstanceBindings &, std::string &)> create;
    };

    class NativePipelinePassCatalog
    {
    public:
        bool Register(NativePipelinePassContract contract, std::string &diagnostic);
        std::shared_ptr<const NativePipelinePassContract> Find(std::string_view type) const;
        std::string Describe() const;
        std::string DescribeStatic() const;
    private:
        std::map<std::string, std::shared_ptr<const NativePipelinePassContract>> contracts_;
    };

    struct PipelineImportProvider
    {
        data::PipelineResourceKind kind = data::PipelineResourceKind::Texture;
        std::optional<graphics::RenderTargetDesc> texture;
        std::optional<graphics::BufferDesc> buffer;
        bool frame_extent = false;
        std::string name;
        bool writable = true;
        uint32_t frame_extent_shift = 0;
    };

    struct PipelineCompileEnvironment
    {
        std::map<std::string, PipelineImportProvider> providers;
        std::map<std::string, bool> features, capabilities;
        uint32_t width = 1, height = 1;
        uint64_t max_texture_bytes = 512ULL * 1024 * 1024;
        uint64_t renderer_context_id = 0;
        std::string selected_root, selection_provenance;
    };

    struct CompiledPipeline
    {
        struct Instance
        {
            std::shared_ptr<const NativePipelinePassContract> contract;
            PipelineInstanceBindings bindings;
            PipelineRecordCallback record;
        };
        std::shared_ptr<const data::PipelineArtifact> artifact;
        RenderGraphCompileResult compilation;
        std::map<uint64_t, Instance> instances;
        std::map<std::string, RenderGraphResourceHandle> resources;
        std::map<std::string, RenderGraphResourceHandle> exports;
        std::string compatibility_hash;
        bool Instantiate(std::string &diagnostic);
        bool Record(uint64_t key, const RenderGraphPassContext &context) const;
    };

    struct PipelineCompileResult
    {
        std::unique_ptr<CompiledPipeline> pipeline;
        std::vector<data::PipelineDiagnostic> diagnostics;
        explicit operator bool() const noexcept { return pipeline != nullptr && diagnostics.empty(); }
    };

    std::string PipelineEnvironmentSignature(const PipelineCompileEnvironment &environment);

    PipelineCompileResult CompilePipelineArtifact(
        std::shared_ptr<const data::PipelineArtifact> artifact,
        const NativePipelinePassCatalog &catalog, const PipelineCompileEnvironment &environment);
}
