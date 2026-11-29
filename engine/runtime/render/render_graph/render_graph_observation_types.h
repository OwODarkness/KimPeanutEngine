#pragma once

#include <cstdint>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

namespace kpengine::render
{
    enum class GraphMetricUnit : uint8_t { Count, Bytes, Milliseconds, Ratio, Scalar };
    enum class GraphMetricAggregation : uint8_t { Sum, Latest, Minimum, Maximum };

    struct GraphMetricDescriptor
    {
        std::string id;
        GraphMetricUnit unit = GraphMetricUnit::Count;
        GraphMetricAggregation aggregation = GraphMetricAggregation::Sum;
        std::string producer;
        friend bool operator==(const GraphMetricDescriptor &, const GraphMetricDescriptor &) = default;
    };

    struct GraphMetricValue
    {
        std::string id;
        std::optional<double> value;
    };

    struct RenderGraphPassMetadata
    {
        std::string instance_id;
        std::string type_id;
        uint32_t type_version = 1;
        std::vector<std::string> tags;
        std::string condition_expression;
        std::source_location source;
        std::vector<GraphMetricDescriptor> metrics;
        std::string source_file;
        std::string source_pointer;
        std::string instantiation_chain, source_revision, bundle_revision, selected_root, selection_provenance;
        uint64_t renderer_context_id = 0;
        std::string binding_provenance;
        std::string configuration_hash;
    };

    std::string MakeGraphInstanceId(std::string_view name);
}
