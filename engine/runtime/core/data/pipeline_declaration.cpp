#include "pipeline_declaration.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>
#include <nlohmann/json.hpp>

namespace kpengine::data
{
    namespace
    {
        using Json = nlohmann::json;
        struct Invalid { std::string pointer, code, message; };

        std::string Escape(std::string_view name)
        {
            std::string escaped;
            for (char c : name) escaped += c == '~' ? "~0" : c == '/' ? "~1" : std::string(1, c);
            return escaped;
        }
        std::string Field(const std::string &at, std::string_view name) { return at + "/" + Escape(name); }
        [[noreturn]] void Fail(std::string at, std::string message, std::string code = "invalid_source")
        { throw Invalid{std::move(at), std::move(code), std::move(message)}; }

        void Object(const Json &value, const std::string &at, std::initializer_list<std::string_view> fields)
        {
            if (!value.is_object()) Fail(at, "expected an object");
            for (const auto &[key, unused] : value.items())
            {
                (void)unused;
                if (std::find(fields.begin(), fields.end(), key) == fields.end())
                    Fail(Field(at, key), "unknown field", "unknown_field");
            }
        }
        const Json &Required(const Json &value, const char *key, const std::string &at)
        {
            if (!value.contains(key)) Fail(Field(at, key), "required field is missing");
            return value.at(key);
        }
        std::string Text(const Json &value, const std::string &at)
        {
            if (!value.is_string() || value.get_ref<const std::string &>().empty() || value.get_ref<const std::string &>().size() > 512)
                Fail(at, "expected a nonempty string of at most 512 bytes");
            return value.get<std::string>();
        }
        void Name(std::string_view name, const std::string &at, bool namespaced = false)
        {
            if (name.empty() || name.size() > 128) Fail(at, "invalid identifier");
            for (const auto c : name)
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                      (namespaced && (c == '.' || c == '-')))) Fail(at, "invalid identifier");
        }
        uint64_t Unsigned(const Json &value, const std::string &at, uint64_t maximum)
        {
            if ((!value.is_number_unsigned() && !value.is_number_integer()) ||
                (value.is_number_integer() && !value.is_number_unsigned() && value.get<int64_t>() < 0))
                Fail(at, "expected a positive integer");
            const auto number = value.get<uint64_t>();
            if (!number || number > maximum) Fail(at, "integer is outside supported bounds");
            return number;
        }
        void SizedObject(const Json &value, const std::string &at, size_t maximum)
        {
            if (!value.is_object() || value.size() > maximum) Fail(at, "expected a bounded object");
        }

        PipelinePredicate Predicate(const Json &value, const std::string &at, size_t depth = 0, size_t *nodes = nullptr)
        {
            size_t root_nodes = 0;
            if (!nodes) nodes = &root_nodes;
            if (++*nodes > 64) Fail(at, "predicate exceeds 64 nodes");
            if (depth > 8) Fail(at, "predicate depth exceeds eight");
            PipelinePredicate result; result.pointer = at;
            if (value.is_boolean()) { result.value = value.get<bool>(); return result; }
            Object(value, at, {"feature", "capability", "not", "all", "any"});
            if (value.size() != 1) Fail(at, "predicate requires exactly one operation");
            const auto key = value.begin().key(); const auto &operand = value.begin().value();
            if (key == "feature" || key == "capability")
            {
                result.kind = key == "feature" ? PipelinePredicate::Kind::Feature : PipelinePredicate::Kind::Capability;
                result.name = Text(operand, Field(at, key)); Name(result.name, Field(at, key), true);
            }
            else if (key == "not")
            { result.kind = PipelinePredicate::Kind::Not; result.operands.push_back(Predicate(operand, Field(at, key), depth + 1, nodes)); }
            else
            {
                if (!operand.is_array() || operand.empty() || operand.size() > 16) Fail(Field(at, key), "expected one to sixteen predicates");
                result.kind = key == "all" ? PipelinePredicate::Kind::All : PipelinePredicate::Kind::Any;
                for (size_t i = 0; i < operand.size(); ++i)
                    result.operands.push_back(Predicate(operand[i], Field(at, key) + "/" + std::to_string(i), depth + 1, nodes));
            }
            return result;
        }

        PipelineInputDeclaration Input(const Json &value, const std::string &at, size_t depth = 0)
        {
            if (depth > 8) Fail(at, "reference fallback depth exceeds eight", "capacity");
            if (value.is_string()) return {Text(value, at), {}, at};
            Object(value, at, {"source", "fallback", "when"});
            PipelineInputDeclaration result{Text(Required(value, "source", at), Field(at, "source")), {}, at};
            if (value.contains("fallback"))
            {
                if (value.at("fallback").is_string()) result.fallback = Text(value.at("fallback"), Field(at, "fallback"));
                else result.fallback_input = std::make_shared<const PipelineInputDeclaration>(Input(value.at("fallback"), Field(at, "fallback"), depth + 1));
            }
            if (value.contains("when")) result.when = Predicate(value.at("when"), Field(at, "when"));
            return result;
        }

        PipelineResourceDeclaration Resource(const Json &value, const std::string &at, bool imported)
        {
            Object(value, at, imported ? std::initializer_list<std::string_view>{"kind", "provider"}
                                     : std::initializer_list<std::string_view>{"kind", "format", "width", "height", "samples", "extent", "bytes"});
            PipelineResourceDeclaration result; result.pointer = at;
            const auto kind = Text(Required(value, "kind", at), Field(at, "kind"));
            if (kind == "texture") result.kind = PipelineResourceKind::Texture;
            else if (kind == "buffer") result.kind = PipelineResourceKind::Buffer;
            else if (kind == "acceleration_structure") result.kind = PipelineResourceKind::AccelerationStructure;
            else Fail(Field(at, "kind"), "unknown resource kind");
            if (imported)
            { result.provider = Text(Required(value, "provider", at), Field(at, "provider")); return result; }
            if (result.kind == PipelineResourceKind::AccelerationStructure) Fail(at, "acceleration structures require an import provider");
            if (result.kind == PipelineResourceKind::Buffer)
            {
                Object(value, at, {"kind", "bytes"});
                result.bytes = Unsigned(Required(value, "bytes", at), Field(at, "bytes"), uint64_t{1} << 32);
                return result;
            }
            Object(value, at, {"kind", "format", "width", "height", "samples", "extent"});
            result.format = Text(Required(value, "format", at), Field(at, "format"));
            const auto extent = value.contains("extent") ? Text(value.at("extent"), Field(at, "extent")) : "fixed";
            if (extent != "fixed" && extent != "frame") Fail(Field(at, "extent"), "expected fixed or frame");
            result.frame_extent = extent == "frame";
            if (result.frame_extent && (value.contains("width") || value.contains("height"))) Fail(at, "frame extent cannot specify fixed dimensions");
            if (!result.frame_extent)
            {
                result.width = static_cast<uint32_t>(Unsigned(Required(value, "width", at), Field(at, "width"), 16384));
                result.height = static_cast<uint32_t>(Unsigned(Required(value, "height", at), Field(at, "height"), 16384));
            }
            if (value.contains("samples")) result.samples = static_cast<uint32_t>(Unsigned(value.at("samples"), Field(at, "samples"), 64));
            return result;
        }

        struct Container
        {
            bool object;
            std::string pointer, key;
            size_t index = 0;
            std::set<std::string> keys;
        };
    }

    std::string PipelineContentHash(std::string_view content)
    {
        uint64_t hash = 14695981039346656037ULL;
        for (const unsigned char c : content) { hash ^= c; hash *= 1099511628211ULL; }
        std::ostringstream stream; stream << std::hex << std::setw(16) << std::setfill('0') << hash;
        return stream.str();
    }

    PipelineParseResult ParsePipelineDocument(std::string_view text, std::string source)
    {
        try
        {
            if (text.size() > kMaxPipelineSourceBytes) Fail("", "source exceeds one MiB", "capacity");
            std::vector<Container> stack;
            const auto next = [&]() -> std::string {
                if (stack.empty()) return "";
                return Field(stack.back().pointer, stack.back().object ? stack.back().key : std::to_string(stack.back().index));
            };
            const auto advance = [&]() { if (!stack.empty() && !stack.back().object) ++stack.back().index; };
            const auto root = Json::parse(text, [&](int depth, Json::parse_event_t event, Json &parsed) {
                if (depth > 32) Fail(next(), "JSON nesting exceeds 32", "capacity");
                if (event == Json::parse_event_t::object_start || event == Json::parse_event_t::array_start)
                    stack.push_back({event == Json::parse_event_t::object_start, next(), {}, 0, {}});
                else if (event == Json::parse_event_t::key)
                {
                    auto key = parsed.get<std::string>();
                    if (!stack.back().keys.insert(key).second) Fail(Field(stack.back().pointer, key), "duplicate object key", "duplicate_key");
                    stack.back().key = std::move(key);
                }
                else if (event == Json::parse_event_t::object_end || event == Json::parse_event_t::array_end)
                { stack.pop_back(); advance(); }
                else if (event == Json::parse_event_t::value) advance();
                return true;
            });
            Object(root, "", {"schema_version", "id", "imports", "resources", "passes", "exports", "dependencies"});
            auto document = std::make_shared<PipelineDocument>(); document->source = source;
            if (Unsigned(Required(root, "schema_version", ""), "/schema_version", UINT32_MAX) != 1)
                Fail("/schema_version", "unsupported schema version", "schema_version");
            document->id = Text(Required(root, "id", ""), "/id"); Name(document->id, "/id", true);
            for (const auto *group : {"imports", "resources"}) if (root.contains(group))
            {
                const auto at = Field("", group); SizedObject(root.at(group), at, 256);
                auto &destination = std::string_view(group) == "imports" ? document->imports : document->resources;
                for (const auto &[name, value] : root.at(group).items())
                { const auto loc = Field(at, name); Name(name, loc); destination.emplace(name, Resource(value, loc, std::string_view(group) == "imports")); }
            }
            const auto &passes = Required(root, "passes", "");
            if (!passes.is_array() || passes.empty() || passes.size() > 256) Fail("/passes", "expected one to 256 passes");
            std::set<std::string> ids;
            for (size_t i = 0; i < passes.size(); ++i)
            {
                const auto at = "/passes/" + std::to_string(i); const auto &value = passes[i];
                Object(value, at, {"id", "type", "type_version", "when", "inputs", "outputs", "parameters", "depends_on"});
                PipelinePassDeclaration pass; pass.pointer = at;
                pass.id = Text(Required(value, "id", at), Field(at, "id")); Name(pass.id, Field(at, "id"));
                if (!ids.insert(pass.id).second) Fail(Field(at, "id"), "duplicate pass instance ID");
                pass.type = Text(Required(value, "type", at), Field(at, "type")); Name(pass.type, Field(at, "type"), true);
                pass.type_version = static_cast<uint32_t>(Unsigned(Required(value, "type_version", at), Field(at, "type_version"), UINT32_MAX));
                if (value.contains("when")) pass.when = Predicate(value.at("when"), Field(at, "when"));
                for (const auto *group : {"inputs", "outputs", "parameters"}) if (value.contains(group))
                {
                    const auto loc = Field(at, group); SizedObject(value.at(group), loc, 64);
                    for (const auto &[name, entry] : value.at(group).items())
                    {
                        const auto field = Field(loc, name); Name(name, field);
                        if (std::string_view(group) == "inputs") pass.inputs.emplace(name, Input(entry, field));
                        else if (std::string_view(group) == "outputs")
                        {
                            Object(entry, field, {"resource", "predecessor", "load"});
                            PipelineOutputDeclaration output; output.pointer = field;
                            output.resource = Text(Required(entry, "resource", field), Field(field, "resource"));
                            if (entry.contains("predecessor"))
                            {
                                if (entry.at("predecessor").is_string()) output.predecessor = Text(entry.at("predecessor"), Field(field, "predecessor"));
                                else output.predecessor_input = Input(entry.at("predecessor"), Field(field, "predecessor"));
                            }
                            if (entry.contains("load")) output.load = Text(entry.at("load"), Field(field, "load"));
                            if (output.load != "load" && output.load != "clear" && output.load != "native") Fail(Field(field, "load"), "supported load operations are clear, load and native");
                            if (output.load == "load" && !output.predecessor && !output.predecessor_input) Fail(Field(field, "predecessor"), "preserving write requires an explicit predecessor");
                            pass.outputs.emplace(name, std::move(output));
                        }
                        else
                        {
                            PipelineParameter parameter;
                            if (entry.is_boolean()) parameter = entry.get<bool>();
                            else if (entry.is_number_unsigned() && entry.get<uint64_t>() > INT64_MAX) Fail(field, "integer exceeds signed 64-bit range");
                            else if (entry.is_number_integer()) parameter = entry.get<int64_t>();
                            else if (entry.is_number_float() && std::isfinite(entry.get<double>())) parameter = entry.get<double>();
                            else if (entry.is_string()) parameter = Text(entry, field);
                            else Fail(field, "expected a finite scalar parameter");
                            pass.parameters.emplace(name, std::move(parameter));
                        }
                    }
                }
                if (value.contains("depends_on"))
                {
                    const auto &dependencies = value.at("depends_on");
                    if (!dependencies.is_array() || dependencies.size() > 256) Fail(Field(at, "depends_on"), "expected bounded dependency array");
                    for (size_t j = 0; j < dependencies.size(); ++j)
                    {
                        const auto field = Field(at, "depends_on") + "/" + std::to_string(j);
                        if (dependencies[j].is_string())
                        { auto name = Text(dependencies[j], field); Name(name, field); pass.depends_on.push_back(std::move(name)); }
                        else
                        {
                            Object(dependencies[j], field, {"pass", "when"});
                            PipelinePassDependency dependency; dependency.pointer = field;
                            dependency.pass = Text(Required(dependencies[j], "pass", field), Field(field, "pass"));
                            Name(dependency.pass, Field(field, "pass"));
                            dependency.when = Predicate(Required(dependencies[j], "when", field), Field(field, "when"));
                            pass.conditional_dependencies.push_back(std::move(dependency));
                        }
                    }
                }
                document->passes.push_back(std::move(pass));
            }
            const auto &exports = Required(root, "exports", ""); SizedObject(exports, "/exports", 64);
            if (exports.empty()) Fail("/exports", "at least one output is required");
            for (const auto &[name, value] : exports.items())
            { Name(name, Field("/exports", name)); document->exports.emplace(name, Input(value, Field("/exports", name))); }
            if (root.contains("dependencies"))
            {
                SizedObject(root.at("dependencies"), "/dependencies", 128);
                for (const auto &[name, value] : root.at("dependencies").items())
                {
                    const auto at = Field("/dependencies", name); Name(name, at); Object(value, at, {"path", "type"});
                    PipelineDependencyDeclaration dependency{Text(Required(value, "path", at), Field(at, "path")), Text(Required(value, "type", at), Field(at, "type")), at};
                    if (dependency.type != "shader_program" && dependency.type != "material") Fail(Field(at, "type"), "unsupported dependency type");
                    document->dependencies.emplace(name, std::move(dependency));
                }
            }
            document->canonical_source = root.dump();
            return {std::move(document), {}};
        }
        catch (const Invalid &error) { return {{}, {{std::move(source), error.pointer, error.code, error.message}}}; }
        catch (const Json::exception &error) { return {{}, {{std::move(source), "", "json_syntax", error.what()}}}; }
    }
}
