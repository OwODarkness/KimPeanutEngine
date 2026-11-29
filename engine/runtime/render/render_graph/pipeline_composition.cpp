#include "pipeline_composition.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace kpengine::render
{
    namespace
    {
        using Input = data::PipelineInputDeclaration;
        using Predicate = data::PipelinePredicate;
        struct Invalid { data::PipelineDiagnostic diagnostic; };

        Predicate Both(Predicate left, Predicate right)
        {
            if (left.kind == Predicate::Kind::Constant && left.value) return right;
            if (right.kind == Predicate::Kind::Constant && right.value) return left;
            Predicate result; result.kind = Predicate::Kind::All;
            result.operands = {std::move(left), std::move(right)}; return result;
        }

        bool ParameterValid(const data::PipelineParameter &value, const data::PipelinePublicParameter &schema)
        {
            if (schema.type == "boolean") return std::holds_alternative<bool>(value);
            if (schema.type == "string") return std::holds_alternative<std::string>(value);
            const auto integer = std::get_if<int64_t>(&value);
            const auto number = std::get_if<double>(&value);
            if (!integer && (!number || schema.type == "integer")) return false;
            const auto scalar = integer ? static_cast<double>(*integer) : *number;
            return std::isfinite(scalar) && (!schema.minimum || scalar >= *schema.minimum) && (!schema.maximum || scalar <= *schema.maximum);
        }

        struct Context
        {
            std::shared_ptr<const data::PipelineDocument> document;
            std::string identity, prefix, chain;
            std::vector<std::string> namespace_path;
            Context *parent = nullptr;
            const data::PipelineComponent *instance = nullptr;
            Predicate when;
            std::map<std::string, data::PipelineParameter> parameters;
            std::map<std::string, data::PipelineSourceLocation> parameter_origins;
            std::map<std::string, std::unique_ptr<Context>> children;
        };

        std::string Qualified(const Context &context, const std::string &local)
        {
            std::string result;
            for (const auto &segment : context.namespace_path) result += segment + "/";
            return result + local;
        }

        class Composer
        {
        public:
            Composer(std::shared_ptr<const data::PipelineArtifact> artifact, const NativePipelinePassCatalog &catalog)
                : artifact_(std::move(artifact)), catalog_(catalog) {}

            std::shared_ptr<const data::PipelineArtifact> Run()
            {
                if (!artifact_->bundle || artifact_->document->kind != "root")
                    Fail({}, "", "composition requires a root and a prepared source bundle");
                root_.document = artifact_->document; root_.identity = artifact_->bundle->root;
                flattened_ = std::make_shared<data::PipelineDocument>();
                flattened_->feature_overrides = root_.document->feature_overrides;
                flattened_->id = root_.document->id; flattened_->source = root_.document->source;
                flattened_->source_revision = artifact_->bundle->revision;
                flattened_->canonical_source = root_.document->canonical_source;
                Build(root_, 0);
                for (const auto &[scope, parameters] : artifact_->instance_parameters)
                    for (const auto &[name, unused] : parameters)
                    { (void)unused; if (!consumed_overrides_.contains({scope, name})) Fail(root_, "/instance_parameters/" + scope + "/" + name, "unknown component instance or public parameter override"); }
                Flatten(root_);
                for (const auto &[name, output] : root_.document->exports) flattened_->exports[name] = Rewrite(root_, output);
                auto result = std::make_shared<data::PipelineArtifact>(*artifact_);
                result->document = flattened_;
                return result;
            }

        private:
            [[noreturn]] void Fail(const Context &context, const std::string &pointer, const std::string &message) const
            {
                throw Invalid{{context.document ? context.document->source : artifact_->document->source,
                    pointer, "composition", message + (context.chain.empty() ? "" : "\n  instantiated from " + context.chain)}};
            }

            void Origin(const Context &context, const std::string &pointer)
            {
                flattened_->source_map[context.prefix + pointer] = {context.document->source, pointer, context.chain};
            }

            void Build(Context &context, size_t depth)
            {
                if (depth > 8) Fail(context, "", "component depth exceeds eight");
                if (++expanded_contexts_ > 512) Fail(context, "", "expanded composition exceeds 512 component contexts");
                expanded_native_instances_ += context.document->passes.size();
                if (expanded_native_instances_ > 256) Fail(context, "/passes", "expanded graph exceeds 256 native instances");
                if (context.document->schema_version != 2) Fail(context, "", "component must use schema v2");
                Origin(context, "");
                for (const auto &[name, schema] : context.document->public_parameters)
                {
                    if (schema.default_value && !ParameterValid(*schema.default_value, schema)) Fail(context, schema.pointer + "/default", "invalid public parameter default");
                    auto value = schema.default_value;
                    data::PipelineSourceLocation origin{context.document->source, schema.pointer + "/default", context.chain};
                    if (context.instance)
                    {
                        const auto &instance = *context.instance;
                        if (const auto found = instance.parameters.find(name); found != instance.parameters.end())
                        {
                            value = found->second;
                            origin = {context.parent->document->source, instance.pointer + "/parameters/" + name, context.parent->chain};
                        }
                        if (const auto found = instance.parameter_forwards.find(name); found != instance.parameter_forwards.end())
                        {
                            if (!context.parent->parameters.contains(found->second)) Fail(*context.parent, instance.pointer + "/parameters/" + name, "undeclared forwarded parameter");
                            value = context.parent->parameters.at(found->second);
                            origin = context.parent->parameter_origins.at(found->second);
                        }
                    }
                    const auto scope = Qualified(context, "");
                    const auto override = artifact_->instance_parameters.find(scope.empty() ? "" : scope.substr(0, scope.size() - 1));
                    if (override != artifact_->instance_parameters.end())
                        if (const auto parameter = override->second.find(name); parameter != override->second.end())
                        {
                            value = parameter->second;
                            auto token = override->first;
                            size_t at = 0;
                            while ((at = token.find('/', at)) != std::string::npos) { token.replace(at, 1, "~1"); at += 2; }
                            origin = {artifact_->overlay_source, "/instance_parameters/" + token + "/" + name, context.chain};
                            consumed_overrides_.insert({override->first, name});
                        }
                    if (!value || !ParameterValid(*value, schema)) Fail(context, schema.pointer, "missing, incorrectly typed or out-of-range public parameter '" + name + "'");
                    context.parameters[name] = *value; context.parameter_origins[name] = std::move(origin);
                }
                if (context.instance)
                {
                    const auto check = [&](const auto &bindings, const auto &ports, const char *group) {
                        for (const auto &[name, unused] : bindings)
                        { (void)unused; if (!ports.contains(name)) Fail(*context.parent, context.instance->pointer + "/" + group + "/" + name, "unknown public binding"); }
                        for (const auto &[name, port] : ports)
                            if (!port.optional && !bindings.contains(name)) Fail(*context.parent, context.instance->pointer + "/" + group + "/" + name, "required public binding is missing");
                    };
                    check(context.instance->inputs, context.document->public_inputs, "inputs");
                    check(context.instance->targets, context.document->public_targets, "targets");
                    for (const auto &[name, unused] : context.instance->parameters)
                    { (void)unused; if (!context.document->public_parameters.contains(name)) Fail(*context.parent, context.instance->pointer + "/parameters/" + name, "unknown public parameter"); }
                    for (const auto &[name, unused] : context.instance->parameter_forwards)
                    { (void)unused; if (!context.document->public_parameters.contains(name)) Fail(*context.parent, context.instance->pointer + "/parameters/" + name, "unknown forwarded public parameter"); }
                }
                for (const auto &instance : context.document->components)
                {
                    const auto edge = artifact_->bundle->component_sources.find({context.identity, instance.id});
                    if (edge == artifact_->bundle->component_sources.end() || !artifact_->bundle->documents.contains(edge->second))
                        Fail(context, instance.pointer + "/asset", "missing pinned component source");
                    auto child = std::make_unique<Context>();
                    child->identity = edge->second; child->document = artifact_->bundle->documents.at(edge->second);
                    child->parent = &context; child->instance = &instance;
                    child->namespace_path = context.namespace_path; child->namespace_path.push_back(instance.id);
                    child->prefix = context.prefix + instance.pointer;
                    child->chain = context.chain + (context.chain.empty() ? "" : " <- ") + context.document->source + "#" + instance.pointer;
                    child->when = Both(context.when, PredicateAt(context, instance.when));
                    if (child->document->kind != "fragment") Fail(context, instance.pointer + "/asset", "component is not a fragment");
                    Build(*child, depth + 1); context.children.emplace(instance.id, std::move(child));
                }
            }

            std::string ConnectionPointer(Context &context, const Input &input, size_t depth = 0)
            {
                if (depth > 64) Fail(context, input.pointer, "cycle in public input bindings");
                if (input.source.starts_with("$inputs.") && context.instance)
                {
                    const auto binding = context.instance->inputs.find(input.source.substr(8));
                    if (binding != context.instance->inputs.end()) return ConnectionPointer(*context.parent, binding->second, depth + 1);
                }
                return context.prefix + input.pointer;
            }

            data::PipelineSourceLocation TargetOrigin(Context &context, const std::string &reference,
                                                       const std::string &pointer, size_t depth = 0)
            {
                if (depth > 64) Fail(context, pointer, "cycle in public target bindings");
                if (reference.starts_with("$targets.") && context.instance)
                {
                    const auto binding = context.instance->targets.find(reference.substr(9));
                    if (binding != context.instance->targets.end())
                        return TargetOrigin(*context.parent, binding->second,
                            context.instance->pointer + "/targets/" + binding->first, depth + 1);
                }
                return {context.document->source, pointer, context.chain};
            }

            Input Rewrite(Context &context, const Input &input, size_t depth = 0)
            {
                if (depth > 64) Fail(context, input.pointer, "cycle or excessive public connection expansion");
                Origin(context, input.pointer);
                Input result = input; result.pointer = context.prefix + input.pointer;
                result.when = PredicateAt(context, input.when);
                const auto dot = input.source.find('.');
                const auto owner = input.source.substr(0, dot);
                const auto port = dot == std::string::npos ? "" : input.source.substr(dot + 1);
                bool substituted = false;
                Predicate boundary_when;
                if (owner == "$inputs")
                {
                    if (!context.instance || !context.document->public_inputs.contains(port) || !context.instance->inputs.contains(port))
                        Fail(context, input.pointer, "unbound public input");
                    result = Rewrite(*context.parent, context.instance->inputs.at(port), depth + 1); substituted = true;
                }
                else if (owner == "$targets")
                {
                    result.source = Target(context, input.source, input.pointer, depth + 1);
                }
                else if (owner == "$resources" || owner == "$imports") result.source = owner + "." + Qualified(context, port);
                else if (context.children.contains(owner))
                {
                    auto &child = *context.children.at(owner);
                    if (!child.document->public_outputs.contains(port) || !child.document->exports.contains(port))
                        Fail(context, input.pointer, "unknown public output or private-name access: " + input.source);
                    result = Rewrite(child, child.document->exports.at(port), depth + 1); substituted = true;
                    boundary_when = child.when;
                }
                else
                {
                    if (dot == std::string::npos || port.find('.') != std::string::npos || owner.find('/') != std::string::npos)
                        Fail(context, input.pointer, "reference must address one local pass or public component output");
                    result.source = Qualified(context, owner) + "." + port;
                }
                if (substituted)
                {
                    result.availability = Both(boundary_when, Both(result.when, result.availability));
                    result.when = PredicateAt(context, input.when);
                }
                std::optional<Input> fallback;
                if (input.fallback) fallback = Rewrite(context, Input{*input.fallback, {}, input.pointer + "/fallback"}, depth + 1);
                if (input.fallback_input) fallback = Rewrite(context, *input.fallback_input, depth + 1);
                if (fallback)
                {
                    // Caller fallback follows the public output's own fallback chain.
                    AppendFallback(result, *fallback, depth);
                }
                else if (!substituted) { result.fallback.reset(); result.fallback_input.reset(); }
                result.pointer = ConnectionPointer(context, input);
                return result;
            }

            void AppendFallback(Input &input, const Input &fallback, size_t depth)
            {
                if (depth > 64) Fail(root_, "", "expanded fallback chain exceeds limit");
                if (input.fallback_input)
                { auto next = *input.fallback_input; AppendFallback(next, fallback, depth + 1); input.fallback_input = std::make_shared<const Input>(std::move(next)); }
                else { input.fallback.reset(); input.fallback_input = std::make_shared<const Input>(fallback); }
            }

            std::string Target(Context &context, const std::string &reference, const std::string &pointer, size_t depth = 0)
            {
                if (depth > 64) Fail(context, pointer, "target alias cycle");
                const auto dot = reference.find('.'); const auto owner = reference.substr(0, dot);
                const auto port = dot == std::string::npos ? "" : reference.substr(dot + 1);
                if (owner == "$targets")
                {
                    if (!context.instance || !context.document->public_targets.contains(port) || !context.instance->targets.contains(port)) Fail(context, pointer, "unknown write target");
                    return Target(*context.parent, context.instance->targets.at(port), context.instance->pointer + "/targets/" + port, depth + 1);
                }
                if (owner != "$resources" && owner != "$imports") Fail(context, pointer, "write target must bind a resource root");
                const auto &group = owner == "$imports" ? context.document->imports : context.document->resources;
                if (!group.contains(port)) Fail(context, pointer, "unknown write target root");
                return owner + "." + Qualified(context, port);
            }

            Predicate PredicateAt(const Context &context, Predicate value)
            {
                value.pointer = context.prefix + value.pointer;
                for (auto &child : value.operands) child = PredicateAt(context, child);
                return value;
            }

            [[noreturn]] void FailResolved(const Context &context, const std::string &pointer, const std::string &message) const
            {
                data::PipelineDiagnostic diagnostic{context.document->source, pointer, "composition", message};
                size_t longest = 0;
                for (const auto &[prefix, origin] : flattened_->source_map)
                    if (!prefix.empty() && (pointer == prefix || pointer.starts_with(prefix + "/")) && prefix.size() > longest)
                    {
                        longest = prefix.size(); diagnostic.source = origin.source;
                        diagnostic.pointer = origin.pointer + pointer.substr(prefix.size());
                        diagnostic.message = message + (origin.instantiation_chain.empty() ? "" : "\n  instantiated from " + origin.instantiation_chain);
                    }
                if (!longest && !context.chain.empty()) diagnostic.message += "\n  instantiated from " + context.chain;
                throw Invalid{std::move(diagnostic)};
            }

            void CheckKind(const Context &context, const Input &input, data::PipelineResourceKind expected, size_t depth = 0)
            {
                if (depth > 64) FailResolved(context, input.pointer, "cycle in typed public connections");
                auto reference = input.source;
                if (!reference.starts_with('$'))
                {
                    const auto dot = reference.find('.'); const auto id = reference.substr(0, dot);
                    const auto pass = std::find_if(flattened_->passes.begin(), flattened_->passes.end(), [&](const auto &p) { return p.id == id; });
                    if (pass == flattened_->passes.end() || !pass->outputs.contains(reference.substr(dot + 1))) FailResolved(context, input.pointer, "unknown public output producer");
                    reference = pass->outputs.at(reference.substr(dot + 1)).resource;
                }
                const auto dot = reference.find('.'); const auto name = reference.substr(dot + 1);
                const auto &group = reference.starts_with("$imports.") ? flattened_->imports : flattened_->resources;
                if (!group.contains(name) || group.at(name).kind != expected) FailResolved(context, input.pointer, "public port/resource kind mismatch");
                if (input.fallback_input) CheckKind(context, *input.fallback_input, expected, depth + 1);
            }

            std::string Dependency(Context &context, const std::string &reference, const std::string &pointer)
            {
                if (reference.find('.') == std::string::npos) return Qualified(context, reference);
                const auto rewritten = Rewrite(context, Input{reference, {}, pointer});
                if (rewritten.source.starts_with('$')) Fail(context, pointer, "dependency must identify a single public output producer");
                return rewritten.source.substr(0, rewritten.source.find('.'));
            }

            void Flatten(Context &context)
            {
                for (const auto &[name, resource] : context.document->imports)
                { auto copy = resource; copy.pointer = context.prefix + resource.pointer; flattened_->imports.emplace(Qualified(context, name), std::move(copy)); }
                for (const auto &[name, resource] : context.document->resources)
                { auto copy = resource; copy.pointer = context.prefix + resource.pointer; flattened_->resources.emplace(Qualified(context, name), std::move(copy)); }
                for (const auto &source : context.document->passes)
                {
                    if (flattened_->passes.size() >= 256) Fail(context, source.pointer, "expanded graph exceeds 256 native instances");
                    auto pass = source; pass.id = Qualified(context, source.id);
                    pass.pointer = context.prefix + source.pointer;
                    pass.source = context.document->source; pass.source_pointer = source.pointer; pass.instantiation_chain = context.chain;
                    pass.when = Both(context.when, PredicateAt(context, source.when));
                    for (auto &[name, input] : pass.inputs) input = Rewrite(context, input);
                    for (auto &[name, output] : pass.outputs)
                    {
                        Origin(context, output.pointer); output.pointer = context.prefix + output.pointer;
                        flattened_->source_map[output.pointer + "/resource"] = TargetOrigin(context, output.resource, source.outputs.at(name).pointer + "/resource");
                        output.resource = Target(context, output.resource, source.outputs.at(name).pointer + "/resource");
                        if (source.outputs.at(name).predecessor)
                        { output.predecessor_input = Rewrite(context, Input{*source.outputs.at(name).predecessor, {}, source.outputs.at(name).pointer + "/predecessor"}); output.predecessor.reset(); }
                        else if (source.outputs.at(name).predecessor_input) output.predecessor_input = Rewrite(context, *source.outputs.at(name).predecessor_input);
                    }
                    for (const auto &[name, parameter] : source.parameter_forwards)
                    {
                        if (!context.parameters.contains(parameter)) Fail(context, source.pointer + "/parameters/" + name, "undeclared forwarded parameter");
                        pass.parameters[name] = context.parameters.at(parameter);
                        flattened_->source_map[pass.pointer + "/parameters/" + name] = context.parameter_origins.at(parameter);
                        const auto native = catalog_.Find(pass.type);
                        if (native && native->parameters.contains(name))
                        {
                            const auto &schema = context.document->public_parameters.at(parameter); const auto &contract = native->parameters.at(name);
                            using ParameterKind = PipelineParameterContract::Kind;
                            const bool compatible_type =
                                (contract.kind == ParameterKind::Boolean && schema.type == "boolean") ||
                                (contract.kind == ParameterKind::Integer && schema.type == "integer") ||
                                (contract.kind == ParameterKind::Number && (schema.type == "integer" || schema.type == "number")) ||
                                (contract.kind == ParameterKind::String && schema.type == "string");
                            if (!compatible_type) Fail(context, schema.pointer + "/type", "public parameter type exceeds native contract");
                            if ((contract.minimum && (!schema.minimum || *schema.minimum < *contract.minimum)) ||
                                (contract.maximum && (!schema.maximum || *schema.maximum > *contract.maximum)))
                                Fail(context, schema.pointer, "public parameter range exceeds native contract");
                        }
                    }
                    pass.parameter_forwards.clear();
                    for (auto &dependency : pass.depends_on) dependency = Dependency(context, dependency, source.pointer + "/depends_on");
                    for (auto &dependency : pass.conditional_dependencies)
                    { dependency.pass = Dependency(context, dependency.pass, dependency.pointer); dependency.when = PredicateAt(context, dependency.when); dependency.pointer = context.prefix + dependency.pointer; }
                    flattened_->passes.push_back(std::move(pass));
                }
                for (auto &[name, child] : context.children) { (void)name; Flatten(*child); }
            }

        public:
            void ValidateInterfaces(Context &context)
            {
                if (context.instance)
                {
                    for (const auto &[name, port] : context.document->public_inputs)
                        if (context.instance->inputs.contains(name)) CheckKind(context, Rewrite(*context.parent, context.instance->inputs.at(name)), port.kind);
                    for (const auto &[name, port] : context.document->public_targets)
                        if (context.instance->targets.contains(name)) CheckKind(context, Input{Target(context, "$targets." + name, port.pointer), {}, port.pointer}, port.kind);
                    for (const auto &[name, port] : context.document->public_outputs) CheckKind(context, Rewrite(context, context.document->exports.at(name)), port.kind);
                }
                for (auto &[name, child] : context.children) { (void)name; ValidateInterfaces(*child); }
            }

            std::shared_ptr<const data::PipelineArtifact> Compose()
            { auto result = Run(); ValidateInterfaces(root_); return result; }

        private:
            std::shared_ptr<const data::PipelineArtifact> artifact_;
            const NativePipelinePassCatalog &catalog_;
            std::set<std::pair<std::string, std::string>> consumed_overrides_;
            size_t expanded_contexts_ = 0, expanded_native_instances_ = 0;
            Context root_;
            std::shared_ptr<data::PipelineDocument> flattened_;
        };
    }

    PipelineCompositionResult ComposePipelineArtifact(
        std::shared_ptr<const data::PipelineArtifact> artifact, const NativePipelinePassCatalog &catalog)
    {
        if (!artifact || !artifact->document) return {{}, {{"", "", "artifact", "pipeline source is missing"}}};
        if (artifact->document->schema_version == 1) return {std::move(artifact), {}};
        try { return {Composer(std::move(artifact), catalog).Compose(), {}}; }
        catch (const Invalid &error) { return {{}, {error.diagnostic}}; }
    }
}
