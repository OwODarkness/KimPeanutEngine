#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace kpengine::data
{
    enum class PipelineResourceKind : uint8_t { Texture, Buffer, AccelerationStructure };
    using PipelineParameter = std::variant<bool, int64_t, double, std::string>;

    struct PipelineDiagnostic
    {
        std::string source;
        std::string pointer;
        std::string code;
        std::string message;
    };

    struct PipelinePredicate
    {
        enum class Kind : uint8_t { Constant, Feature, Capability, Not, All, Any };
        Kind kind = Kind::Constant;
        bool value = true;
        std::string name;
        std::vector<PipelinePredicate> operands;
        std::string pointer;
    };

    struct PipelineResourceDeclaration
    {
        PipelineResourceKind kind = PipelineResourceKind::Texture;
        std::string provider;
        std::string format;
        uint32_t width = 1, height = 1, samples = 1;
        uint64_t bytes = 0;
        bool frame_extent = false;
        std::string pointer;
        std::vector<std::string> color_formats;
        uint32_t frame_extent_shift = 0;
    };

    struct PipelineInputDeclaration
    {
        std::string source;
        std::optional<std::string> fallback;
        std::string pointer;
        std::shared_ptr<const PipelineInputDeclaration> fallback_input;
        PipelinePredicate when;
        PipelinePredicate availability;
    };

    struct PipelineOutputDeclaration
    {
        std::string resource;
        std::optional<std::string> predecessor;
        std::string load = "clear";
        std::string pointer;
        std::optional<PipelineInputDeclaration> predecessor_input;
    };

    struct PipelinePassDependency
    {
        std::string pass, pointer;
        PipelinePredicate when;
    };

    struct PipelinePassDeclaration
    {
        std::string id, type;
        uint32_t type_version = 1;
        PipelinePredicate when;
        std::map<std::string, PipelineInputDeclaration> inputs;
        std::map<std::string, PipelineOutputDeclaration> outputs;
        std::map<std::string, PipelineParameter> parameters;
        std::vector<std::string> depends_on;
        std::string pointer;
        std::vector<PipelinePassDependency> conditional_dependencies;
        std::map<std::string, std::string> parameter_forwards;
        std::string source, source_pointer, instantiation_chain;
    };

    struct PipelineInterfacePort
    {
        PipelineResourceKind kind = PipelineResourceKind::Texture;
        bool optional = false;
        std::string pointer;
    };

    struct PipelinePublicParameter
    {
        std::string type, pointer;
        std::optional<PipelineParameter> default_value;
        std::optional<double> minimum, maximum;
    };

    struct PipelineComponent
    {
        std::string id, asset, pointer;
        PipelinePredicate when;
        std::map<std::string, PipelineInputDeclaration> inputs;
        std::map<std::string, std::string> targets;
        std::map<std::string, PipelineParameter> parameters;
        std::map<std::string, std::string> parameter_forwards;
    };

    struct PipelineSourceLocation
    {
        std::string source, pointer, instantiation_chain;
    };

    struct PipelineDependencyDeclaration
    {
        std::string path;
        std::string type;
        std::string pointer;
    };

    struct PipelineDocument
    {
        uint32_t schema_version = 1;
        std::string id, source, canonical_source;
        std::map<std::string, PipelineResourceDeclaration> imports, resources;
        std::vector<PipelinePassDeclaration> passes;
        std::map<std::string, PipelineInputDeclaration> exports;
        std::map<std::string, PipelineDependencyDeclaration> dependencies;
        std::string kind = "root";
        std::map<std::string, bool> feature_overrides;
        std::string source_revision;
        std::map<std::string, PipelineInterfacePort> public_inputs, public_targets, public_outputs;
        std::map<std::string, PipelinePublicParameter> public_parameters;
        std::vector<PipelineComponent> components;
        std::map<std::string, PipelineSourceLocation> source_map;
    };

    struct PipelineParseResult
    {
        std::shared_ptr<const PipelineDocument> document;
        std::vector<PipelineDiagnostic> diagnostics;
        explicit operator bool() const noexcept { return document != nullptr && diagnostics.empty(); }
    };

    struct PipelineDependencyRevision
    {
        std::string name;
        uint64_t asset_identity = 0;
        // Empty is explicitly unavailable, not a claim that identity hashes content.
        std::optional<std::string> content_revision;
    };

    struct PipelineArtifact
    {
        std::shared_ptr<const PipelineDocument> document;
        std::string definition_hash;
        std::vector<PipelineDependencyRevision> dependencies;
        std::shared_ptr<const struct PipelineSourceBundle> bundle;
        std::map<std::string, std::map<std::string, PipelineParameter>> instance_parameters;
        std::string overlay_source;
    };

    struct PipelineSourceBundle
    {
        std::string root;
        std::map<std::string, std::shared_ptr<const PipelineDocument>> documents;
        // (document identity, component ID) -> canonical child identity.
        std::map<std::pair<std::string, std::string>, std::string> component_sources;
        std::string revision;
        std::map<std::string, std::string> source_bytes;
        size_t parsed_sources = 0, reused_sources = 0;
    };

    inline constexpr size_t kMaxPipelineSourceBytes = 1024 * 1024;
    PipelineParseResult ParsePipelineDocument(std::string_view text, std::string source);
    std::string PipelineContentHash(std::string_view content);
}
