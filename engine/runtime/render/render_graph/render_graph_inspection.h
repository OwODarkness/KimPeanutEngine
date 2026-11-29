#pragma once

#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "render_graph_observation.h"

namespace kpengine::render
{
    struct GraphInspectionRequest
    {
        std::string operation = "snapshot";
        std::string token;
        std::string other_token;
        std::string id;
        uint64_t offset = 0;
        uint64_t limit = 32;
        std::string kind = "latest";
        std::string pass_id;
        std::string outcome = "executed";
    };

    struct GraphInspectionResult
    {
        bool succeeded = false;
        std::string code;
        std::string json;
    };

    // Pins completed observations, never live renderer state or native objects.
    class RenderGraphInspection
    {
    public:
        static constexpr size_t kSnapshotCapacity = 8;
        static constexpr uint64_t kPageCapacity = 64;
        explicit RenderGraphInspection(
            std::function<std::shared_ptr<const RenderGraphObservationFrame>()> source,
            std::function<std::shared_ptr<const RenderGraphObservationFrame>()> failure_source = {})
            : source_(std::move(source)), failure_source_(std::move(failure_source)) {}
        GraphInspectionResult Query(const GraphInspectionRequest &request);

    private:
        struct Pin { std::string token; std::shared_ptr<const RenderGraphObservationFrame> frame; };
        std::function<std::shared_ptr<const RenderGraphObservationFrame>()> source_;
        std::function<std::shared_ptr<const RenderGraphObservationFrame>()> failure_source_;
        std::mutex mutex_;
        std::deque<Pin> pins_;
        uint64_t next_token_ = 1;
    };

    std::string SerializeGraphObservation(const RenderGraphObservationFrame &frame,
                                         uint64_t offset = 0, uint64_t limit = 64);
}
