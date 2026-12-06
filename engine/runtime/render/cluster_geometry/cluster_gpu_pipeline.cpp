#include "cluster_gpu_pipeline.h"
#include <stdexcept>

namespace kpengine::render::cluster_gpu_detail
{
    namespace
    {
        constexpr const char *names[]{"queue_a", "queue_b",   "dispatch", "commands",
                                      "draws",   "instances", "sections", "state", "controls"};
        constexpr RenderFrameResourceRole roles[]{
            RenderFrameResourceRole::ClusterQueueA,      RenderFrameResourceRole::ClusterQueueB,
            RenderFrameResourceRole::ClusterDispatch,    RenderFrameResourceRole::ClusterCommands,
            RenderFrameResourceRole::ClusterDrawRecords, RenderFrameResourceRole::ClusterInstances,
            RenderFrameResourceRole::ClusterSections,    RenderFrameResourceRole::ClusterState, RenderFrameResourceRole::ClusterControls};
        PipelinePortContract Port(size_t i, RenderGraphUsage usage,
                                  RenderGraphStage stage = RenderGraphStage::ComputeShader)
        {
            PipelinePortContract p;
            p.kind = data::PipelineResourceKind::Buffer;
            p.usage = usage;
            p.stage = stage;
            p.frame_role = roles[i];
            p.loads = {RenderGraphAttachmentOp::None};
            return p;
        }
        data::PipelinePredicate Feature(const char *name)
        {
            data::PipelinePredicate p;
            p.kind = data::PipelinePredicate::Kind::Feature;
            p.name = name;
            return p;
        }
    } // namespace
    const std::vector<graphics::DescriptorBindingDesc> &ComputeLayout(uint32_t stage)
    {
        // Optimized shaders omit unused bindings; the checked RHI requires an exact layout.
        static const auto layouts = []
        {
            std::array<std::vector<graphics::DescriptorBindingDesc>, 4> result;
            constexpr std::array<uint16_t, 4> masks{0x2ff, 0x29c, 0x1ff, 0x1e4};
            for (size_t s = 0; s < result.size(); ++s)
                for (uint32_t b = 0; b < 10; ++b)
                    if (masks[s] & (1u << b))
                        result[s].push_back({b, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER,
                            ShaderStage::SHADER_STAGE_COMPUTE,
                            b == 0 || b == 1 || b == 2 || b == 8 ? graphics::StorageBindingAccess::ReadOnly
                                                                  : graphics::StorageBindingAccess::ReadWrite});
            return result;
        }();
        return layouts.at(stage);
    }
    void RegisterPasses(NativePipelinePassCatalog &catalog, StageRecorder record)
    {
        for (uint32_t stage = 0; stage < 4; ++stage)
        {
            NativePipelinePassContract c;
            c.type =
                "cluster.gpu." + std::string(std::array{"reset", "setup", "traverse", "finalize"}[stage]);
            c.owner = "Render/ClusterGpuSelection";
            c.retained_external_reads = true;
            c.parameters["parity"] = {PipelineParameterContract::Kind::Integer,
                                      data::PipelineParameter{int64_t{0}}, 0, 1};
            c.parameters["parity"].impact = PipelineParameterContract::Impact::RecordingOnly;
            for (size_t i = 0; i < 9; ++i)
            {
                c.inputs[std::string(names[i]) + "_read"] = Port(i, RenderGraphUsage::StorageRead);
                if (i != 5 && i != 6 && i != 8)
                    c.outputs[names[i]] = Port(i, RenderGraphUsage::StorageWrite);
            }
            auto metadata = Port(5, RenderGraphUsage::StorageRead);
            metadata.frame_role = RenderFrameResourceRole::ClusterMetadata;
            c.inputs["metadata"] = metadata;
            if (stage == 2)
                c.inputs["arguments"] =
                    Port(2, RenderGraphUsage::IndirectArguments, RenderGraphStage::DrawIndirect);
            c.create = [record, stage](const PipelineInstanceBindings &b,
                                       std::string &) -> PipelineRecordCallback
            {
                const auto parity = uint32_t(std::get<int64_t>(b.parameters.at("parity")));
                return [record, stage, parity](const RenderGraphPassContext &context)
                { return record(stage, parity, context); };
            };
            std::string error;
            if (!catalog.Register(std::move(c), error))
                throw std::runtime_error(error);
        }
        NativePipelinePassContract c;
        c.type = "cluster.gpu.readback";
        c.owner = "Render/ClusterGpuSelection";
        c.side_effect = true;
        c.retained_external_reads = true;
        c.inputs["draws"] = Port(4, RenderGraphUsage::StorageRead, RenderGraphStage::FragmentShader);
        PipelinePortContract target;
        target.frame_role = RenderFrameResourceRole::ClusterDiagnostic;
        target.usage = RenderGraphUsage::ColorAttachment;
        target.stage = RenderGraphStage::None;
        target.formats = {TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM};
        target.loads = {RenderGraphAttachmentOp::Clear};
        c.outputs["target"] = target;
        c.create = [record](const auto &, std::string &) -> PipelineRecordCallback
        { return [record](const auto &context) { return record(4, 0, context); }; };
        std::string error;
        if (!catalog.Register(std::move(c), error))
            throw std::runtime_error(error);
    }
    std::shared_ptr<const data::PipelineArtifact>
    Augment(std::shared_ptr<const data::PipelineArtifact> source)
    {
        auto a = std::make_shared<data::PipelineArtifact>(*source);
        auto d = std::make_shared<data::PipelineDocument>(*source->document);
        if (d->imports.contains("cg4_commands"))
            return source;
        for (const auto name : names)
        {
            data::PipelineResourceDeclaration r;
            r.kind = data::PipelineResourceKind::Buffer;
            r.provider = "cluster." + std::string(name);
            d->imports["cg4_" + std::string(name)] = r;
        }
        data::PipelineResourceDeclaration metadata;
        metadata.kind = data::PipelineResourceKind::Buffer;
        metadata.provider = "cluster.metadata";
        d->imports["cg4_metadata"] = metadata;
        data::PipelineResourceDeclaration target;
        target.provider = "cluster.diagnostic";
        d->imports["cg4_diagnostic"] = target;
        std::array<std::string, 9> current;
        for (size_t i = 0; i < 9; ++i)
            current[i] = "$imports.cg4_" + std::string(names[i]);
        const auto add = [&](std::string id, std::string type, uint32_t parity, bool dispatch)
        {
            data::PipelinePassDeclaration p;
            p.id = id;
            p.type = "cluster.gpu." + type;
            p.when = Feature("cluster_gpu");
            p.parameters["parity"] = int64_t(parity);
            for (size_t i = 0; i < 9; ++i)
            {
                data::PipelineInputDeclaration in;
                in.source = current[i];
                p.inputs[std::string(names[i]) + "_read"] = in;
            }
            data::PipelineInputDeclaration metadata;
            metadata.source = "$imports.cg4_metadata";
            p.inputs["metadata"] = metadata;
            if (dispatch)
            {
                data::PipelineInputDeclaration in;
                in.source = current[2];
                p.inputs["arguments"] = in;
            }
            for (size_t i = 0; i < 9; ++i)
                if (i != 5 && i != 6 && i != 8)
                {
                    data::PipelineOutputDeclaration out;
                    out.resource = "$imports.cg4_" + std::string(names[i]);
                    out.predecessor = current[i];
                    out.load = "native";
                    p.outputs[names[i]] = out;
                    current[i] = id + "." + names[i];
                }
            d->passes.push_back(std::move(p));
        };
        add("cg4_reset", "reset", 0, false);
        for (uint32_t level = 0; level < 32; ++level)
        {
            add("cg4_setup_" + std::to_string(level), "setup", level % 2, false);
            add("cg4_traverse_" + std::to_string(level), "traverse", level % 2, true);
        }
        add("cg4_finalize", "finalize", 0, false);
        for (auto &p : d->passes)
            if (p.type == "render.gbuffer")
            {
                for (const auto &[port, i] :
                     std::array<std::pair<const char *, size_t>, 5>{{{"cg4_commands", 3},
                                                                     {"cg4_instances_vs", 5},
                                                                     {"cg4_instances_fs", 5},
                                                                     {"cg4_draws_vs", 4},
                                                                     {"cg4_draws_fs", 4}}})
                {
                    data::PipelineInputDeclaration in;
                    in.source = current[i];
                    in.when = Feature("cluster_gpu");
                    p.inputs[port] = in;
                }
            }
        data::PipelinePassDeclaration p;
        p.id = "cg4_readback";
        p.type = "cluster.gpu.readback";
        p.when.kind = data::PipelinePredicate::Kind::All;
        p.when.operands = {Feature("cluster_gpu"), Feature("cluster_compare")};
        data::PipelineInputDeclaration in;
        in.source = current[4];
        p.inputs["draws"] = in;
        data::PipelineOutputDeclaration out;
        out.resource = "$imports.cg4_diagnostic";
        p.outputs["target"] = out;
        const auto diagnostic_when = p.when;
        d->passes.push_back(std::move(p));
        for (auto &pass : d->passes)
            if (pass.type == "render.editor_composite")
                pass.conditional_dependencies.push_back({"cg4_readback", {}, diagnostic_when});
        a->document = d;
        a->definition_hash = data::PipelineContentHash(source->definition_hash + "/cg4-abi1-bfs32");
        return a;
    }
} // namespace kpengine::render::cluster_gpu_detail
