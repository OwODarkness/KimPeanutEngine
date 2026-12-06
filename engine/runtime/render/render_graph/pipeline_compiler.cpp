#include "pipeline_compiler.h"
#include "pipeline_composition.h"
#include "data/texture_mipmap.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <type_traits>
#include <nlohmann/json.hpp>

namespace kpengine::render
{
    namespace
    {
        using Kind = data::PipelineResourceKind;
        using Json = nlohmann::json;
        struct Invalid { std::string pointer, code, message; };
        [[noreturn]] void Fail(std::string pointer, std::string message, std::string code = "semantic")
        { throw Invalid{std::move(pointer), std::move(code), std::move(message)}; }

        Json ParameterJson(const data::PipelineParameter &value)
        { return std::visit([](const auto &item) { return Json(item); }, value); }

        bool ParameterValid(const data::PipelineParameter &value, const PipelineParameterContract &contract)
        {
            using Type = PipelineParameterContract::Kind;
            const auto *number = std::get_if<double>(&value);
            const auto *integer = std::get_if<int64_t>(&value);
            const auto *text = std::get_if<std::string>(&value);
            if (contract.kind == Type::Boolean) return std::holds_alternative<bool>(value);
            if (contract.kind == Type::String || contract.kind == Type::Enum)
                return text && (contract.kind == Type::String || std::find(contract.values.begin(), contract.values.end(), *text) != contract.values.end());
            if (!integer && (!number || contract.kind == Type::Integer)) return false;
            const double numeric = integer ? static_cast<double>(*integer) : *number;
            return std::isfinite(numeric) && (!contract.minimum || numeric >= *contract.minimum) && (!contract.maximum || numeric <= *contract.maximum);
        }

        Json PortJson(const PipelinePortContract &port)
        {
            constexpr const char *kinds[]{"texture", "buffer", "acceleration_structure"};
            constexpr const char *usages[]{"undefined", "sampled", "color_attachment", "depth_attachment", "transfer_source",
                "transfer_destination", "as_build_input", "as_build_output", "as_read", "storage_read", "storage_write", "present", "indirect_arguments", "vertex_input", "index_input"};
            constexpr const char *stages[]{"none", "fragment_shader", "compute_shader", "ray_tracing_shader", "transfer", "vertex_shader", "draw_indirect", "vertex_input"};
            static_assert(std::size(usages)==static_cast<size_t>(RenderGraphUsage::IndexInput)+1);
            static_assert(std::size(stages)==static_cast<size_t>(RenderGraphStage::VertexInput)+1);
            Json formats = Json::array();
            for (const auto format : port.formats)
            {
                switch (format)
                {
                case TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM: formats.push_back("rgba8_unorm"); break;
                case TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB: formats.push_back("rgba8_srgb"); break;
                case TextureFormat::TEXTURE_FORMAT_RGBA16F: formats.push_back("rgba16f"); break;
                case TextureFormat::TEXTURE_FORMAT_RG32F: formats.push_back("rg32f"); break;
                default: formats.push_back("native_format_" + std::to_string(static_cast<int>(format))); break;
                }
            }
            Json layout;
            if (port.layout)
            {
                layout = {{"colors", Json::array()}, {"depth", port.layout->depth ? Json(port.layout->depth->format) : Json()}};
                for (const auto &attachment : port.layout->color_attachments) layout["colors"].push_back(attachment.format);
            }
            return {{"kind", port.kind}, {"usage", port.usage}, {"stage", port.stage}, {"optional", port.optional},
                {"frame_role", port.frame_role ? Json(*port.frame_role) : Json()}, {"layout", layout}, {"required_provider", port.required_provider},
                {"kind_name", kinds[static_cast<size_t>(port.kind)]}, {"usage_name", usages[static_cast<size_t>(port.usage)]},
                {"stage_name", stages[static_cast<size_t>(port.stage)]}, {"format_names", formats},
                {"formats", port.formats}, {"samples", port.samples}, {"loads", port.loads},
                {"scope", {port.scope.all, port.scope.color_mask, port.scope.depth}}};
        }

        Json PredicateJson(const data::PipelinePredicate &predicate)
        {
            using Op = data::PipelinePredicate::Kind;
            if (predicate.kind == Op::Constant) return predicate.value;
            if (predicate.kind == Op::Feature || predicate.kind == Op::Capability)
                return {{predicate.kind == Op::Feature ? "feature" : "capability", predicate.name}};
            if (predicate.kind == Op::Not) return {{"not", PredicateJson(predicate.operands.front())}};
            Json children = Json::array(); for (const auto &child : predicate.operands) children.push_back(PredicateJson(child));
            return {{predicate.kind == Op::All ? "all" : "any", children}};
        }

        TextureFormat Format(const std::string &name, const std::string &pointer)
        {
            if (name == "rgba8_unorm") return TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM;
            if (name == "rgba8_srgb") return TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB;
            if (name == "rg32f") return TextureFormat::TEXTURE_FORMAT_RG32F;
            if (name == "rgba16f") return TextureFormat::TEXTURE_FORMAT_RGBA16F;
            if (name == "r8_unorm") return TextureFormat::TEXTURE_FORMAT_R8_UNORM;
            Fail(pointer, "unsupported transient texture format", "format");
        }

        class Lowering
        {
        public:
            Lowering(std::shared_ptr<const data::PipelineArtifact> artifact, const NativePipelinePassCatalog &catalog,
                     const PipelineCompileEnvironment &environment)
                : artifact_(std::move(artifact)), document_(*artifact_->document), catalog_(catalog), environment_(environment) {}

            std::unique_ptr<CompiledPipeline> Run()
            {
                if (!environment_.width || !environment_.height || environment_.width > 16384 || environment_.height > 16384)
                    Fail("", "frame extent is outside supported bounds", "extent");
                result_ = std::make_unique<CompiledPipeline>(); result_->artifact = artifact_;
                ValidatePasses();
                DeclareResources();
                ValidateReferences();
                DeclarePasses();
                for (size_t i = 0; i < document_.passes.size(); ++i) if (enabled_[i]) ResolvePass(i);
                for (const auto &[name, output] : document_.exports)
                {
                    if (!Evaluate(output.when)) continue;
                    const auto handle = ResolveInput(output);
                    result_->exports[name] = handle;
                    std::visit([&](const auto &typed) {
                        using T = std::decay_t<decltype(typed)>;
                        if constexpr (std::is_same_v<T, GraphTextureHandle>) graph_.ExportTexture(typed, name);
                        else if constexpr (std::is_same_v<T, GraphBufferHandle>) graph_.ExportBuffer(typed, name);
                        else graph_.ExportAccelerationStructure(typed, name);
                    }, handle);
                }
                result_->compilation = graph_.Compile();
                if (!result_->compilation.Succeeded())
                {
                    const auto &diagnostic = result_->compilation.diagnostics.front();
                    std::string pointer = "/passes";
                    if (diagnostic.pass && diagnostic.pass->index < document_.passes.size())
                    {
                        const auto &pass = document_.passes[diagnostic.pass->index]; pointer = pass.pointer;
                        for (const auto &[name, output] : pass.outputs)
                        {
                            (void)name;
                            if (output.resource == diagnostic.resource_name) { pointer = output.pointer; break; }
                        }
                        for (const auto &[name, input] : pass.inputs)
                        {
                            (void)name;
                            if (input.source == diagnostic.resource_name) { pointer = input.pointer; break; }
                        }
                    }
                    Fail(pointer, diagnostic.message, "graph_compile");
                }
                Json compatibility{{"artifact", artifact_->definition_hash}, {"catalog", Json::parse(catalog_.Describe())},
                    {"conditions", observed_conditions_}, {"resources", resource_signature_}};
                result_->compatibility_hash = data::PipelineContentHash(compatibility.dump());
                return std::move(result_);
            }

        private:
            bool Evaluate(const data::PipelinePredicate &predicate)
            {
                using Op = data::PipelinePredicate::Kind;
                if (predicate.kind == Op::Constant) return predicate.value;
                if (predicate.kind == Op::Feature || predicate.kind == Op::Capability)
                {
                    const auto &values = predicate.kind == Op::Feature ? environment_.features : environment_.capabilities;
                    const auto found = values.find(predicate.name);
                    if (found == values.end()) Fail(predicate.pointer, "unknown feature/capability '" + predicate.name + "'", "condition");
                    observed_conditions_[(predicate.kind == Op::Feature ? "feature:" : "capability:") + predicate.name] = found->second;
                    return found->second;
                }
                if (predicate.kind == Op::Not) return !Evaluate(predicate.operands.front());
                bool value = predicate.kind == Op::All;
                for (const auto &operand : predicate.operands)
                {
                    const bool evaluated = Evaluate(operand);
                    value = predicate.kind == Op::All ? value && evaluated : value || evaluated;
                }
                return value;
            }

            void ValidatePasses()
            {
                for (size_t i = 0; i < document_.passes.size(); ++i)
                {
                    const auto &pass = document_.passes[i];
                    if (!indices_.emplace(pass.id, i).second) Fail(pass.pointer + "/id", "duplicate instance ID");
                    auto contract = catalog_.Find(pass.type);
                    if (!contract) Fail(pass.pointer + "/type", "unregistered native pass type", "unknown_type");
                    if (contract->version != pass.type_version) Fail(pass.pointer + "/type_version", "native ABI version mismatch", "abi");
                    contracts_.push_back(std::move(contract));
                    enabled_.push_back(Evaluate(pass.when));
                    if (enabled_.back()) for (const auto &capability : contracts_.back()->required_capabilities)
                    {
                        const auto found = environment_.capabilities.find(capability);
                        observed_conditions_["capability:" + capability] = found != environment_.capabilities.end() && found->second;
                        if (found == environment_.capabilities.end() || !found->second)
                            Fail(pass.pointer + "/type", "required capability unavailable: " + capability, "capability");
                    }
                    auto &instance = result_->instances[i]; instance.contract = contracts_.back(); instance.bindings.id = pass.id;
                    for (const auto &[name, value] : pass.parameters)
                    {
                        const auto schema = contracts_.back()->parameters.find(name);
                        if (schema == contracts_.back()->parameters.end() || !ParameterValid(value, schema->second))
                            Fail(pass.pointer + "/parameters/" + name, "unknown, incorrectly typed or out-of-range parameter", "parameter");
                        instance.bindings.parameters[name] = schema->second.kind == PipelineParameterContract::Kind::Number && std::holds_alternative<int64_t>(value)
                            ? data::PipelineParameter{static_cast<double>(std::get<int64_t>(value))} : value;
                    }
                    for (const auto &[name, schema] : contracts_.back()->parameters) if (!instance.bindings.parameters.contains(name))
                    {
                        if (!schema.default_value) Fail(pass.pointer + "/parameters/" + name, "required parameter is missing", "parameter");
                        const auto &value = *schema.default_value;
                        instance.bindings.parameters[name] = schema.kind == PipelineParameterContract::Kind::Number && std::holds_alternative<int64_t>(value)
                            ? data::PipelineParameter{static_cast<double>(std::get<int64_t>(value))} : value;
                    }
                    const auto validate_ports = [&](const auto &declarations, const auto &ports, const char *group) {
                        for (const auto &[name, unused] : declarations)
                        { (void)unused; if (!ports.contains(name)) Fail(pass.pointer + "/" + group + "/" + name, "unknown native port", "port"); }
                        for (const auto &[name, port] : ports)
                            if (!port.optional && !declarations.contains(name)) Fail(pass.pointer + "/" + group + "/" + name, "required native port is missing", "port");
                    };
                    validate_ports(pass.inputs, contracts_.back()->inputs, "inputs");
                    validate_ports(pass.outputs, contracts_.back()->outputs, "outputs");
                }
                states_.resize(document_.passes.size());
                std::map<std::string, uint32_t> counts;
                for (size_t i = 0; i < contracts_.size(); ++i)
                    if (enabled_[i] && contracts_[i]->max_instances && ++counts[contracts_[i]->type] > contracts_[i]->max_instances)
                        Fail(document_.passes[i].pointer + "/type", "native owner instance capacity exceeded", "instance_capacity");
            }

            void CheckDescription(const PipelineImportProvider &provider, const std::string &pointer)
            {
                if (provider.kind == Kind::Texture)
                {
                    if (!provider.texture) Fail(pointer, "texture provider requires a description", "provider");
                    if (provider.frame_extent_shift > 12 || (!provider.frame_extent && provider.frame_extent_shift))
                        Fail(pointer, "invalid frame extent shift", "description");
                    const auto &desc = *provider.texture;
                    const uint64_t width = provider.frame_extent ? ((environment_.width + (1u << provider.frame_extent_shift) - 1) >> provider.frame_extent_shift) : desc.width;
                    const uint64_t height = provider.frame_extent ? ((environment_.height + (1u << provider.frame_extent_shift) - 1) >> provider.frame_extent_shift) : desc.height;
                    if (!width || !height || width > 16384 || height > 16384 || desc.sample_count != 1 ||
                        (desc.color_attachments.empty() && !desc.depth) || desc.color_attachments.size() > 8)
                        Fail(pointer, "unsupported texture extent, sample count or attachment count", "description");
                    uint64_t bytes_per_pixel = desc.depth ? 4 : 0;
                    for (const auto &attachment : desc.color_attachments)
                    {
                        const auto bytes = data::GetTextureMipByteCount(1, 1, attachment.format);
                        bytes_per_pixel += bytes ? bytes : 16;
                    }
                    const uint64_t bound = width * height * bytes_per_pixel;
                    if (bound > environment_.max_texture_bytes || texture_bytes_ > environment_.max_texture_bytes - bound)
                        Fail(pointer, "conservative texture budget exceeded", "capacity");
                    texture_bytes_ += bound;
                }
                if (provider.kind == Kind::Buffer && provider.buffer && !provider.buffer->capacity_bytes)
                    Fail(pointer, "buffer provider requires a nonempty description", "provider");
            }

            void DeclareResources()
            {
                for (const auto &[id, declaration] : document_.imports)
                {
                    const auto provider = environment_.providers.find(declaration.provider);
                    if (provider == environment_.providers.end() || provider->second.kind != declaration.kind)
                        Fail(declaration.pointer + "/provider", "missing or incorrectly typed import provider", "provider");
                    const auto alias = imported_.find(declaration.provider);
                    if (alias != imported_.end()) result_->resources["$imports." + id] = alias->second;
                    else
                    {
                        CheckDescription(provider->second, declaration.pointer);
                        auto description = provider->second; description.name = declaration.provider;
                        auto handle = DeclareResource("$imports." + id, description, true, 0);
                        imported_.emplace(declaration.provider, handle);
                    }
                }
                uint64_t transient_key = 1;
                for (const auto &[id, declaration] : document_.resources)
                {
                    PipelineImportProvider description; description.kind = declaration.kind; description.frame_extent = declaration.frame_extent; description.frame_extent_shift = declaration.frame_extent_shift;
                    if (description.kind == Kind::Texture)
                    {
                        graphics::RenderTargetDesc desc; desc.width = declaration.width; desc.height = declaration.height; desc.sample_count = declaration.samples;
                        if (declaration.color_formats.empty())
                            desc.color_attachments.push_back({Format(declaration.format, declaration.pointer + "/format")});
                        else for (size_t i = 0; i < declaration.color_formats.size(); ++i)
                            desc.color_attachments.push_back({Format(declaration.color_formats[i], declaration.pointer + "/formats/" + std::to_string(i))});
                        description.texture = std::move(desc);
                    }
                    else if (description.kind == Kind::Buffer)
                    { graphics::BufferDesc desc; desc.capacity_bytes = static_cast<size_t>(declaration.bytes); description.buffer = desc; }
                    CheckDescription(description, declaration.pointer);
                    DeclareResource("$resources." + id, description, false, transient_key++);
                }
            }

            RenderGraphResourceHandle DeclareResource(const std::string &id, const PipelineImportProvider &description, bool imported, uint64_t key)
            {
                RenderGraphResourceHandle handle;
                if (description.kind == Kind::Texture)
                {
                    auto texture = imported ? graph_.ImportTexture(id) : graph_.CreateTexture(id, key);
                    graph_.DescribeTexture(texture, *description.texture, description.frame_extent, description.frame_extent_shift); handle = texture;
                    Json formats = Json::array();
                    for (const auto &color : description.texture->color_attachments)
                        formats.push_back({{"format", color.format}, {"load", color.load_op}, {"store", color.store_op}, {"clear", color.clear_color}});
                    Json depth;
                    if (description.texture->depth)
                    {
                        const auto &attachment = *description.texture->depth;
                        depth = {{"format", attachment.format}, {"load", attachment.load_op}, {"store", attachment.store_op},
                            {"sampled", attachment.shader_readable}, {"clear_depth", attachment.clear_depth}, {"clear_stencil", attachment.clear_stencil}};
                    }
                    resource_signature_[id] = {{"kind", description.kind}, {"formats", formats}, {"depth", depth},
                        {"frame_extent", description.frame_extent}, {"extent_shift", description.frame_extent_shift}, {"samples", description.texture->sample_count},
                        {"width", description.frame_extent ? ((environment_.width + (1u << description.frame_extent_shift) - 1) >> description.frame_extent_shift) : description.texture->width},
                        {"height", description.frame_extent ? ((environment_.height + (1u << description.frame_extent_shift) - 1) >> description.frame_extent_shift) : description.texture->height}};
                }
                else if (description.kind == Kind::Buffer)
                {
                    auto buffer = imported ? graph_.ImportBuffer(id) : graph_.CreateBuffer(id);
                    if (description.buffer) graph_.DescribeBuffer(buffer, *description.buffer); handle = buffer;
                    resource_signature_[id] = {{"kind", description.kind}, {"bytes", description.buffer ? description.buffer->capacity_bytes : 0}};
                }
                else { handle = graph_.ImportAccelerationStructure(id); resource_signature_[id] = {{"kind", description.kind}}; }
                descriptions_[std::visit([](const auto &value) { return std::make_pair(static_cast<uint32_t>(RenderGraphResourceHandle{value}.index()), value.resource); }, handle)] = description;
                result_->resources[id] = handle; return handle;
            }

            Json BindingOrigin(const std::string &pointer) const
            {
                Json result{{"file", document_.source}, {"pointer", pointer}, {"instantiation_chain", ""}};
                size_t longest = 0;
                for (const auto &[prefix, origin] : document_.source_map)
                    if ((pointer == prefix || pointer.starts_with(prefix + "/")) && prefix.size() >= longest)
                    {
                        longest = prefix.size();
                        result = {{"file", origin.source}, {"pointer", origin.pointer + pointer.substr(prefix.size())},
                            {"instantiation_chain", origin.instantiation_chain}};
                    }
                return result;
            }

            void DeclarePasses()
            {
                for (size_t i = 0; i < document_.passes.size(); ++i)
                {
                    const auto &pass = document_.passes[i]; const auto &contract = *contracts_[i];
                    RenderGraphPassDesc desc; desc.name = pass.id; desc.enabled = enabled_[i]; desc.user_key = i;
                    desc.condition = RenderGraphPassCondition::Optional; desc.owner = contract.external ? RenderGraphPassOwner::External : RenderGraphPassOwner::Renderer;
                    desc.side_effect = contract.side_effect; desc.terminal = contract.terminal; desc.failure_policy = contract.failure_policy;
                    desc.retained_external_reads = contract.retained_external_reads;
                    desc.observation.instance_id = pass.id; desc.observation.type_id = pass.type; desc.observation.type_version = pass.type_version;
                    desc.observation.tags = contract.tags;
                    desc.observation.metrics = contract.metrics;
                    desc.observation.condition_expression = PredicateJson(pass.when).dump();
                    desc.observation.source_file = pass.source.empty() ? document_.source : pass.source;
                    desc.observation.source_pointer = pass.source_pointer.empty() ? pass.pointer : pass.source_pointer;
                    desc.observation.instantiation_chain = pass.instantiation_chain;
                    desc.observation.source_revision = artifact_->bundle && artifact_->bundle->documents.contains(desc.observation.source_file)
                        ? artifact_->bundle->documents.at(desc.observation.source_file)->source_revision : document_.source_revision;
                    desc.observation.bundle_revision = artifact_->bundle ? artifact_->bundle->revision : document_.source_revision;
                    desc.observation.renderer_context_id = environment_.renderer_context_id;
                    desc.observation.selected_root = environment_.selected_root.empty() ? document_.source : environment_.selected_root;
                    desc.observation.selection_provenance = environment_.selection_provenance;
                    Json provenance = Json::object();
                    for (const auto &[name, input] : pass.inputs) provenance["inputs"][name] = BindingOrigin(input.pointer);
                    for (const auto &[name, output] : pass.outputs)
                        provenance["outputs"][name] = {{"declaration", BindingOrigin(output.pointer)}, {"target", BindingOrigin(output.pointer + "/resource")}};
                    for (const auto &[name, unused] : pass.parameters)
                    { (void)unused; provenance["parameters"][name] = BindingOrigin(pass.pointer + "/parameters/" + name); }
                    desc.observation.binding_provenance = provenance.dump();
                    Json parameters = Json::object(); for (const auto &[name, value] : result_->instances[i].bindings.parameters) parameters[name] = ParameterJson(value);
                    desc.observation.configuration_hash = data::PipelineContentHash(parameters.dump());
                    refs_.push_back(graph_.AddPass(std::move(desc)));
                }
            }

            RenderGraphResourceHandle ReferenceRoot(std::string_view reference, const std::string &pointer)
            {
                if (reference.starts_with('$'))
                {
                    const auto found = result_->resources.find(std::string(reference));
                    if (found == result_->resources.end()) Fail(pointer, "unknown resource reference", "reference");
                    return found->second;
                }
                const auto dot = reference.find('.');
                if (dot == std::string_view::npos) Fail(pointer, "expected pass.output reference", "reference");
                const auto instance = indices_.find(std::string(reference.substr(0, dot)));
                if (instance == indices_.end()) Fail(pointer, "unknown pass reference", "reference");
                const auto &outputs = document_.passes[instance->second].outputs;
                const auto found = outputs.find(std::string(reference.substr(dot + 1)));
                if (found == outputs.end()) Fail(pointer, "unknown output reference", "reference");
                if (!found->second.resource.starts_with('$')) Fail(found->second.pointer + "/resource", "output requires a resource root", "reference");
                return ReferenceRoot(found->second.resource, pointer);
            }

            void ValidateReferences()
            {
                for (size_t index = 0; index < document_.passes.size(); ++index)
                {
                    const auto &pass = document_.passes[index]; const auto &contract = *contracts_[index];
                    for (const auto &[name, input] : pass.inputs)
                    {
                        ValidateInput(input, &contract.inputs.at(name));
                        if (!contract.inputs.at(name).optional && !Evaluate(input.when))
                            Fail(input.pointer + "/when", "required port cannot be disabled", "port");
                    }
                    for (const auto &[name, output] : pass.outputs)
                    {
                        if (!output.resource.starts_with('$')) Fail(output.pointer + "/resource", "output requires a resource root", "reference");
                        CheckPort(ReferenceRoot(output.resource, output.pointer + "/resource"), contract.outputs.at(name), output.pointer);
                        const auto root = ReferenceRoot(output.resource, output.pointer + "/resource");
                        const auto key = std::visit([](const auto &value) { return std::make_pair(static_cast<uint32_t>(RenderGraphResourceHandle{value}.index()), value.resource); }, root);
                        if (!descriptions_.at(key).writable) Fail(output.pointer + "/resource", "provider is read-only", "provider_access");
                        const auto check_predecessor = [&](const auto &self, const data::PipelineInputDeclaration &input) -> void {
                            if (ReferenceRoot(input.source, input.pointer) != root)
                                Fail(input.pointer, "predecessor belongs to another resource", "lineage");
                            if (input.fallback && ReferenceRoot(*input.fallback, input.pointer + "/fallback") != root)
                                Fail(input.pointer + "/fallback", "predecessor fallback belongs to another resource", "lineage");
                            if (input.fallback_input) self(self, *input.fallback_input);
                        };
                        if (output.predecessor) check_predecessor(check_predecessor,
                            data::PipelineInputDeclaration{*output.predecessor, {}, output.pointer + "/predecessor"});
                        if (output.predecessor_input)
                        { ValidateInput(*output.predecessor_input, nullptr); check_predecessor(check_predecessor, *output.predecessor_input); }
                    }
                    for (size_t i = 0; i < pass.depends_on.size(); ++i)
                        if (!indices_.contains(pass.depends_on[i])) Fail(pass.pointer + "/depends_on/" + std::to_string(i), "unknown dependency", "reference");
                    for (const auto &dependency : pass.conditional_dependencies)
                    {
                        if (!indices_.contains(dependency.pass)) Fail(dependency.pointer + "/pass", "unknown dependency", "reference");
                        Evaluate(dependency.when);
                    }
                }
                for (const auto &[name, output] : document_.exports)
                { (void)name; ValidateInput(output, nullptr); }
            }

            void ValidateInput(const data::PipelineInputDeclaration &input, const PipelinePortContract *port)
            {
                Evaluate(input.when); Evaluate(input.availability);
                const auto root = ReferenceRoot(input.source, input.pointer);
                if (port) CheckPort(root, *port, input.pointer);
                if (input.fallback)
                {
                    const auto fallback = ReferenceRoot(*input.fallback, input.pointer + "/fallback");
                    if (port) CheckPort(fallback, *port, input.pointer + "/fallback");
                }
                if (input.fallback_input) ValidateInput(*input.fallback_input, port);
            }

            void CheckPort(const RenderGraphResourceHandle &handle, const PipelinePortContract &port, const std::string &pointer)
            {
                const auto kind = static_cast<Kind>(handle.index());
                if (kind != port.kind) Fail(pointer, "port/resource kind mismatch", "port_kind");
                const auto key = std::visit([](const auto &value) { return std::make_pair(static_cast<uint32_t>(RenderGraphResourceHandle{value}.index()), value.resource); }, handle);
                const auto &description = descriptions_.at(key);
                if (!port.required_provider.empty() && description.name != port.required_provider)
                    Fail(pointer, "stateful native port requires provider '" + port.required_provider + "'", "port_provider");
                if (kind == Kind::Texture)
                {
                    const auto &desc = *description.texture;
                    if (port.layout)
                    {
                        const auto &expected = *port.layout;
                        if (desc.color_attachments.size() != expected.color_attachments.size() || desc.depth.has_value() != expected.depth.has_value())
                            Fail(pointer, "native attachment layout mismatch", "port_layout");
                        for (size_t i = 0; i < desc.color_attachments.size(); ++i)
                            if (desc.color_attachments[i].format != expected.color_attachments[i].format)
                                Fail(pointer, "native color attachment format mismatch", "port_layout");
                        if (desc.depth && desc.depth->format != expected.depth->format)
                            Fail(pointer, "native depth attachment format mismatch", "port_layout");
                    }
                    if (std::find(port.samples.begin(), port.samples.end(), desc.sample_count) == port.samples.end()) Fail(pointer, "unsupported port sample count", "port_samples");
                    if (!port.formats.empty())
                    {
                        const auto format = !desc.color_attachments.empty() ? desc.color_attachments.front().format : desc.depth->format;
                        if (std::find(port.formats.begin(), port.formats.end(), format) == port.formats.end()) Fail(pointer, "port format mismatch", "port_format");
                    }
                }
            }

            RenderGraphResourceHandle Resolve(std::string_view reference, const std::string &pointer)
            {
                if (reference.starts_with('$'))
                {
                    const auto found = result_->resources.find(std::string(reference));
                    if (found == result_->resources.end()) Fail(pointer, "unknown resource reference", "reference");
                    return found->second;
                }
                const auto dot = reference.find('.');
                if (dot == std::string_view::npos) Fail(pointer, "expected pass.output or $imports/$resources reference", "reference");
                const auto pass = indices_.find(std::string(reference.substr(0, dot)));
                if (pass == indices_.end()) Fail(pointer, "unknown pass reference", "reference");
                if (!enabled_[pass->second]) Fail(pointer, "referenced producer is disabled; declare a fallback", "disabled_source");
                ResolvePass(pass->second);
                const auto &outputs = result_->instances[pass->second].bindings.outputs;
                const auto found = outputs.find(std::string(reference.substr(dot + 1)));
                if (found == outputs.end()) Fail(pointer, "unknown output reference", "reference");
                return found->second;
            }

            RenderGraphResourceHandle ResolveInput(const data::PipelineInputDeclaration &input)
            {
                const auto dot = input.source.find('.');
                const auto source = indices_.find(input.source.substr(0, dot));
                if (!Evaluate(input.when) || !Evaluate(input.availability))
                {
                    if (input.fallback) return Resolve(*input.fallback, input.pointer + "/fallback");
                    if (input.fallback_input) return ResolveInput(*input.fallback_input);
                    Fail(input.pointer, "selected public output has no active branch or fallback", "reference");
                }
                if (!input.source.starts_with('$') && source != indices_.end() && !enabled_[source->second] && input.fallback)
                    return Resolve(*input.fallback, input.pointer + "/fallback");
                if (!input.source.starts_with('$') && source != indices_.end() && !enabled_[source->second] && input.fallback_input)
                    return ResolveInput(*input.fallback_input);
                return Resolve(input.source, input.pointer);
            }

            void ResolvePass(size_t index)
            {
                if (states_[index] == 2) return;
                const auto &pass = document_.passes[index];
                if (states_[index] == 1) Fail(pass.pointer, "cycle in explicit port/predecessor dependencies", "cycle");
                states_[index] = 1;
                auto &bindings = result_->instances[index].bindings; const auto &contract = *contracts_[index];
                for (const auto &dependency : pass.conditional_dependencies)
                {
                    if (!Evaluate(dependency.when)) continue;
                    const auto target = indices_.at(dependency.pass);
                    if (!enabled_[target]) Fail(dependency.pointer, "dependency is disabled", "dependency");
                    ResolvePass(target); graph_.AddDependency(refs_[index].Id(), refs_[target].Id());
                }
                for (size_t i = 0; i < pass.depends_on.size(); ++i)
                {
                    const auto found = indices_.find(pass.depends_on[i]);
                    if (found == indices_.end() || !enabled_[found->second]) Fail(pass.pointer + "/depends_on/" + std::to_string(i), "dependency is missing or disabled", "dependency");
                    ResolvePass(found->second); graph_.AddDependency(refs_[index].Id(), refs_[found->second].Id());
                }
                for (const auto &[name, input] : pass.inputs)
                {
                    if (!Evaluate(input.when)) continue;
                    auto handle = ResolveInput(input); const auto &port = contract.inputs.at(name); CheckPort(handle, port, input.pointer);
                    const bool accepted = std::visit([&](const auto &typed) {
                        using T = std::decay_t<decltype(typed)>;
                        if constexpr (std::is_same_v<T, GraphTextureHandle>) return graph_.ReadTexture(refs_[index].Id(), typed, port.usage, port.scope, port.stage);
                        else if constexpr (std::is_same_v<T, GraphBufferHandle>) return graph_.ReadBuffer(refs_[index].Id(), typed, port.usage, port.stage);
                        else return graph_.ReadAccelerationStructure(refs_[index].Id(), typed, port.usage, port.stage);
                    }, handle);
                    if (!accepted) Fail(input.pointer, "native read contract was rejected", "access");
                    bindings.inputs[name] = handle;
                    if (port.frame_role) bindings.aliases.push_back({*port.frame_role, RenderGraphAccess::Read, handle});
                }
                for (const auto &[name, output] : pass.outputs)
                {
                    if (!output.resource.starts_with("$imports.") && !output.resource.starts_with("$resources.")) Fail(output.pointer + "/resource", "output requires a declared physical resource root", "reference");
                    const auto root = Resolve(output.resource, output.pointer + "/resource");
                    const auto previous = output.predecessor ? Resolve(*output.predecessor, output.pointer + "/predecessor") :
                        (output.predecessor_input ? ResolveInput(*output.predecessor_input) : root);
                    const bool same = std::visit([&](const auto &value) { const auto *other = std::get_if<std::decay_t<decltype(value)>>(&previous); return other && other->resource == value.resource; }, root);
                    if (!same) Fail(output.pointer + "/predecessor", "predecessor belongs to another resource", "lineage");
                    const auto &port = contract.outputs.at(name); CheckPort(previous, port, output.pointer);
                    const auto operation = output.load == "load" ? RenderGraphAttachmentOp::Load :
                        (output.load == "native" ? RenderGraphAttachmentOp::None : RenderGraphAttachmentOp::Clear);
                    if (std::find(port.loads.begin(), port.loads.end(), operation) == port.loads.end()) Fail(output.pointer + "/load", "native contract prohibits this load operation", "access");
                    const auto write = [&](const auto &typed) -> RenderGraphResourceHandle {
                        using T = std::decay_t<decltype(typed)>;
                        std::optional<T> written;
                        if constexpr (std::is_same_v<T, GraphTextureHandle>) written = graph_.WriteTexture(refs_[index].Id(), typed, port.usage, operation, port.scope, port.stage);
                        else if constexpr (std::is_same_v<T, GraphBufferHandle>) written = graph_.WriteBuffer(refs_[index].Id(), typed, port.usage, operation, port.stage);
                        else written = graph_.WriteAccelerationStructure(refs_[index].Id(), typed, port.usage);
                        if (!written) Fail(output.pointer, "invalid write or predecessor version", "lineage");
                        return *written;
                    };
                    bindings.outputs[name] = std::visit(write, previous);
                    if (port.frame_role) bindings.aliases.push_back({*port.frame_role, RenderGraphAccess::Write, bindings.outputs.at(name)});
                }
                states_[index] = 2;
            }

            std::shared_ptr<const data::PipelineArtifact> artifact_;
            const data::PipelineDocument &document_;
            const NativePipelinePassCatalog &catalog_;
            const PipelineCompileEnvironment &environment_;
            RenderGraphBuilder graph_;
            std::unique_ptr<CompiledPipeline> result_;
            std::map<std::string, size_t> indices_;
            std::vector<std::shared_ptr<const NativePipelinePassContract>> contracts_;
            std::vector<bool> enabled_;
            std::vector<uint8_t> states_;
            std::vector<RenderGraphPassRef> refs_;
            std::map<std::string, RenderGraphResourceHandle> imported_;
            std::map<std::pair<uint32_t, uint32_t>, PipelineImportProvider> descriptions_;
            Json observed_conditions_ = Json::object(), resource_signature_ = Json::object();
            uint64_t texture_bytes_ = 0;
        };
    }

    bool NativePipelinePassCatalog::Register(NativePipelinePassContract contract, std::string &diagnostic)
    {
        diagnostic.clear();
        if (contract.type.empty() || contract.owner.empty() || !contract.version || contracts_.contains(contract.type))
        { diagnostic = "invalid or duplicate native pass contract identity"; return false; }
        const auto valid_port = [](const auto &entry) {
            return !entry.first.empty() && static_cast<size_t>(entry.second.kind) <= static_cast<size_t>(Kind::AccelerationStructure) &&
                static_cast<size_t>(entry.second.usage) <= static_cast<size_t>(RenderGraphUsage::IndexInput) &&
                static_cast<size_t>(entry.second.stage) <= static_cast<size_t>(RenderGraphStage::VertexInput);
        };
        if (!std::all_of(contract.inputs.begin(), contract.inputs.end(), valid_port) || !std::all_of(contract.outputs.begin(), contract.outputs.end(), valid_port))
        { diagnostic = "invalid native port contract"; return false; }
        for (const auto &[name, parameter] : contract.parameters)
            if (name.empty() || static_cast<size_t>(parameter.kind) > static_cast<size_t>(PipelineParameterContract::Kind::Enum) ||
                static_cast<size_t>(parameter.impact) > static_cast<size_t>(PipelineParameterContract::Impact::SideEffects) ||
                (parameter.minimum && !std::isfinite(*parameter.minimum)) || (parameter.maximum && !std::isfinite(*parameter.maximum)) ||
                (parameter.minimum && parameter.maximum && *parameter.minimum > *parameter.maximum) ||
                (parameter.default_value && !ParameterValid(*parameter.default_value, parameter)))
            { diagnostic = "invalid native parameter contract"; return false; }
        const auto type = contract.type;
        contracts_.emplace(type, std::make_shared<const NativePipelinePassContract>(std::move(contract)));
        return true;
    }

    std::shared_ptr<const NativePipelinePassContract> NativePipelinePassCatalog::Find(std::string_view type) const
    {
        const auto found = contracts_.find(std::string(type)); return found == contracts_.end() ? nullptr : found->second;
    }

    std::string NativePipelinePassCatalog::Describe() const
    {
        Json result = Json::array();
        for (const auto &[type, contract] : contracts_)
        {
            Json inputs = Json::object(), outputs = Json::object(), parameters = Json::object();
            for (const auto &[name, port] : contract->inputs) inputs[name] = PortJson(port);
            for (const auto &[name, port] : contract->outputs) outputs[name] = PortJson(port);
            for (const auto &[name, parameter] : contract->parameters)
                parameters[name] = {{"kind", parameter.kind}, {"default", parameter.default_value ? ParameterJson(*parameter.default_value) : Json()},
                    {"minimum", parameter.minimum ? Json(*parameter.minimum) : Json()}, {"maximum", parameter.maximum ? Json(*parameter.maximum) : Json()}, {"values", parameter.values}, {"impact", parameter.impact}};
            constexpr const char *impacts[]{"unknown", "recording_only", "history", "resources", "topology", "shader_specialization", "side_effects"};
            for (auto &[name, parameter] : parameters.items())
            { (void)name; parameter["impact_name"] = impacts[parameter.at("impact").get<size_t>()]; }
            result.push_back({{"type", type}, {"version", contract->version}, {"owner", contract->owner}, {"inputs", inputs}, {"outputs", outputs}, {"parameters", parameters},
                {"capabilities", contract->required_capabilities}, {"tags", contract->tags}, {"external", contract->external}, {"terminal", contract->terminal},
                {"side_effect", contract->side_effect}, {"failure_policy", contract->failure_policy}, {"retained_external_reads", contract->retained_external_reads}, {"can_instantiate", bool(contract->create)}});
            result.back()["max_instances"] = contract->max_instances;
            result.back()["native_key"] = contract->native_key ? Json(*contract->native_key) : Json();
            result.back()["metrics"] = Json::array();
            for (const auto &metric : contract->metrics) result.back()["metrics"].push_back({{"id", metric.id}, {"unit", metric.unit}, {"aggregation", metric.aggregation}, {"producer", metric.producer}});
        }
        return result.dump();
    }

    std::string NativePipelinePassCatalog::DescribeStatic() const
    {
        auto contracts = Json::parse(Describe());
        for (auto &contract : contracts) contract.erase("can_instantiate");
        return contracts.dump();
    }

    std::string PipelineEnvironmentSignature(const PipelineCompileEnvironment &environment)
    {
        Json providers = Json::object();
        for (const auto &[name, provider] : environment.providers)
        {
            Json texture, buffer;
            if (provider.texture)
            {
                const auto &desc = *provider.texture; Json colors = Json::array(), depth;
                for (const auto &color : desc.color_attachments) colors.push_back({{"format", color.format}, {"load", color.load_op}, {"store", color.store_op}, {"clear", color.clear_color}});
                if (desc.depth) depth = {{"format", desc.depth->format}, {"load", desc.depth->load_op}, {"store", desc.depth->store_op},
                    {"sampled", desc.depth->shader_readable}, {"clear_depth", desc.depth->clear_depth}, {"clear_stencil", desc.depth->clear_stencil}};
                texture = {{"width", desc.width}, {"height", desc.height}, {"samples", desc.sample_count}, {"colors", colors}, {"depth", depth}};
            }
            if (provider.buffer) buffer = {{"capacity", provider.buffer->capacity_bytes}, {"role", provider.buffer->role}, {"update", provider.buffer->update_mode}, {"usages", provider.buffer->usages}};
            providers[name] = {{"kind", provider.kind}, {"texture", texture}, {"buffer", buffer}, {"frame_extent", provider.frame_extent}, {"extent_shift", provider.frame_extent_shift}, {"writable", provider.writable}, {"name", provider.name}};
        }
        return Json{{"providers", providers}, {"features", environment.features}, {"capabilities", environment.capabilities},
            {"width", environment.width}, {"height", environment.height}, {"max_texture_bytes", environment.max_texture_bytes}}.dump();
    }

    PipelineCompileResult CompilePipelineArtifact(std::shared_ptr<const data::PipelineArtifact> artifact,
        const NativePipelinePassCatalog &catalog, const PipelineCompileEnvironment &environment)
    {
        if (!artifact || !artifact->document) return {{}, {{"", "", "artifact", "prepared pipeline artifact is missing"}}};
        auto selected_environment = environment;
        for (const auto &[name, value] : artifact->document->feature_overrides)
        {
            if (!selected_environment.features.contains(name)) return {{}, {{artifact->document->source, "/features/" + name, "condition", "unknown root feature override"}}};
            selected_environment.features[name] = value && selected_environment.features.at(name);
        }
        const auto composed = ComposePipelineArtifact(std::move(artifact), catalog);
        if (!composed) return {{}, composed.diagnostics};
        const auto &document = *composed.artifact->document;
        try { return {Lowering(composed.artifact, catalog, selected_environment).Run(), {}}; }
        catch (const Invalid &error)
        {
            data::PipelineDiagnostic diagnostic{document.source, error.pointer, error.code, error.message};
            size_t longest = 0;
            for (const auto &[prefix, origin] : document.source_map)
                if ((error.pointer == prefix || error.pointer.starts_with(prefix + "/")) && prefix.size() >= longest)
                {
                    longest = prefix.size(); diagnostic.source = origin.source;
                    diagnostic.pointer = origin.pointer + error.pointer.substr(prefix.size());
                    diagnostic.message = error.message + (origin.instantiation_chain.empty() ? "" : "\n  instantiated from " + origin.instantiation_chain);
                }
            return {{}, {std::move(diagnostic)}};
        }
    }

    bool CompiledPipeline::Instantiate(std::string &diagnostic)
    {
        diagnostic.clear();
        if (!compilation.Succeeded()) { diagnostic = "pipeline has no valid compiled graph"; return false; }
        bool ready = true;
        for (const auto &pass : compilation.graph->Passes())
            if (pass.user_key && pass.owner != RenderGraphPassOwner::External && !instances.at(*pass.user_key).record) ready = false;
        if (ready) return true;
        std::map<uint64_t, PipelineRecordCallback> prepared;
        try
        {
            for (const auto &pass : compilation.graph->Passes())
            {
                if (!pass.user_key || pass.owner == RenderGraphPassOwner::External) continue;
                const auto &instance = instances.at(*pass.user_key);
                if (!instance.contract->create) { diagnostic = "native pass has no executable factory: " + instance.contract->type; return false; }
                auto record = instance.contract->create(instance.bindings, diagnostic);
                if (!record || !diagnostic.empty()) return false;
                prepared.emplace(*pass.user_key, std::move(record));
            }
        }
        catch (const std::exception &error) { diagnostic = error.what(); return false; }
        for (auto &[key, record] : prepared) instances.at(key).record = std::move(record);
        return true;
    }

    bool CompiledPipeline::Record(uint64_t key, const RenderGraphPassContext &context) const
    {
        const auto found = instances.find(key);
        return found != instances.end() && found->second.record && found->second.record(context);
    }
}
