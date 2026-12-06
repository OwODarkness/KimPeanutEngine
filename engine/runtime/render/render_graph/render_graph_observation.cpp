#include "render_graph_observation.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <iomanip>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#include "graphics/backend/common/render_backend.h"

namespace kpengine::render
{
    std::string MakeGraphInstanceId(std::string_view name)
    {
        if (name.ends_with("Pass")) name.remove_suffix(4);
        std::string result;
        for (std::size_t i = 0; i < name.size(); ++i)
        {
            const unsigned char c = static_cast<unsigned char>(name[i]);
            if (!std::isalnum(c))
            {
                if (!result.empty() && result.back() != '_') result += '_';
                continue;
            }
            const bool boundary = std::isupper(c) && i > 0 &&
                (std::islower(static_cast<unsigned char>(name[i - 1])) ||
                 (i + 1 < name.size() && std::islower(static_cast<unsigned char>(name[i + 1]))));
            if (boundary && !result.empty() && result.back() != '_') result += '_';
            result += static_cast<char>(std::tolower(c));
        }
        while (!result.empty() && result.back() == '_') result.pop_back();
        return result.empty() ? "pass" : result;
    }

    std::string GraphResourceId(uint32_t kind, uint32_t resource, uint32_t version)
    {
        return std::string(kind == 0 ? "texture/" : kind == 1 ? "buffer/" : "as/") +
            std::to_string(resource) + "/v" + std::to_string(version);
    }

    GraphObservationPass DescribeGraphPass(const RenderGraphPassDesc &desc, uint32_t token)
    {
        GraphObservationPass result;
        result.token = token;
        result.name = desc.name;
        result.instance_id = desc.observation.instance_id.empty()
            ? MakeGraphInstanceId(desc.name) : desc.observation.instance_id;
        result.type_id = desc.observation.type_id.empty() ? desc.name : desc.observation.type_id;
        result.type_version = desc.observation.type_version;
        result.source_file = desc.observation.source.file_name();
        std::replace(result.source_file.begin(), result.source_file.end(), '\\', '/');
        if (const auto offset = result.source_file.find("engine/"); offset != std::string::npos)
            result.source_file.erase(0, offset);
        result.source_symbol = desc.observation.source.function_name();
        result.source_line = desc.observation.source.line();
        if (!desc.observation.source_file.empty())
        {
            result.source_file = desc.observation.source_file;
            result.source_line = 0;
            result.source_symbol = result.type_id;
        }
        result.source_pointer = desc.observation.source_pointer;
        result.instantiation_chain = desc.observation.instantiation_chain;
        result.source_revision = desc.observation.source_revision;
        result.bundle_revision = desc.observation.bundle_revision;
        result.renderer_context_id = desc.observation.renderer_context_id;
        result.selected_root = desc.observation.selected_root;
        result.selection_provenance = desc.observation.selection_provenance;
        result.binding_provenance = desc.observation.binding_provenance;
        result.configuration_hash = desc.observation.configuration_hash;
        result.tags = desc.observation.tags;
        if (result.tags.empty()) result.tags.push_back("render");
        result.condition_expression = desc.observation.condition_expression;
        result.enabled = desc.enabled;
        result.side_effect = desc.side_effect;
        result.external = desc.owner == RenderGraphPassOwner::External;
        result.terminal = desc.terminal;
        result.required = desc.failure_policy == RenderGraphPassFailurePolicy::Required;
        result.retained_external_reads = desc.retained_external_reads;
        result.user_key = desc.user_key;
        result.metrics = desc.observation.metrics;
        return result;
    }

    void FinalizeObservationCatalog(RenderGraphObservationCatalog &catalog)
    {
        uint64_t hash = 14695981039346656037ull;
        const auto add = [&](std::string_view value)
        {
            for (const unsigned char c : value) hash = (hash ^ c) * 1099511628211ull;
            hash = (hash ^ 0xffu) * 1099511628211ull;
        };
        for (auto &pass : catalog.passes)
        {
            add(pass.instance_id); add(pass.type_id); add(std::to_string(pass.type_version));
            if (!pass.configuration_hash.empty()) add(pass.configuration_hash);
            add(pass.enabled ? "enabled" : "disabled"); add(pass.live ? "live" : "culled");
            add(pass.external ? "external" : "renderer"); add(pass.required ? "required" : "optional");
            add(pass.side_effect ? "side_effect" : "pure");
            add(pass.terminal ? "terminal" : "ordinary");
            add(pass.retained_external_reads ? "retained_reads" : "declared_reads");
            add(pass.condition_expression);
            for (const auto &tag : pass.tags) add(tag);
            for (const auto &use : pass.uses)
            {
                add(use.resource_id); add(std::to_string(static_cast<unsigned>(use.access)));
                add(std::to_string(static_cast<unsigned>(use.usage)));
                add(std::to_string(static_cast<unsigned>(use.stage)));
                add(std::to_string(use.scope.color_mask)); add(use.scope.depth ? "depth" : "color");
                add(use.scope.all ? "all" : "partial");
                add(std::to_string(static_cast<unsigned>(use.attachment_op)));
            }
            for (const auto &edge : pass.dependencies)
            {
                add(std::to_string(edge.producer_token)); add(std::to_string(static_cast<unsigned>(edge.kind)));
                add(edge.resource_id); add(edge.source_field);
            }
            for (const auto &metric : pass.metrics)
            {
                add(metric.id); add(metric.producer); add(std::to_string(static_cast<unsigned>(metric.unit)));
                add(std::to_string(static_cast<unsigned>(metric.aggregation)));
            }
        }
        for (const auto &resource : catalog.resources)
        {
            add(resource.id); add(resource.name); add(resource.imported ? "imported" : "produced");
            add(std::to_string(static_cast<unsigned>(resource.lifetime)));
            add(resource.frame_extent ? "frame_extent" : "fixed_extent");
            add(std::to_string(resource.frame_extent_shift));
            if (resource.producer_token) add(std::to_string(*resource.producer_token));
            if (resource.texture)
            {
                const auto &texture = *resource.texture;
                add(std::to_string(texture.width)); add(std::to_string(texture.height));
                add(std::to_string(texture.sample_count));
                for (const auto &attachment : texture.color_attachments)
                {
                    add(std::to_string(static_cast<unsigned>(attachment.format)));
                    add(std::to_string(static_cast<unsigned>(attachment.load_op)));
                    add(std::to_string(static_cast<unsigned>(attachment.store_op)));
                    for (const auto value : attachment.clear_color) add(std::to_string(value));
                }
                if (texture.depth)
                {
                    add(std::to_string(static_cast<unsigned>(texture.depth->format)));
                    add(std::to_string(static_cast<unsigned>(texture.depth->load_op)));
                    add(std::to_string(static_cast<unsigned>(texture.depth->store_op)));
                    add(std::to_string(texture.depth->clear_depth)); add(std::to_string(texture.depth->clear_stencil));
                    add(texture.depth->shader_readable ? "sampled_depth" : "depth_attachment");
                }
            }
            if (resource.buffer)
            {
                add(std::to_string(resource.buffer->capacity_bytes));
                add(std::to_string(static_cast<uint32_t>(resource.buffer->usages)));
                add(std::to_string(static_cast<unsigned>(resource.buffer->role)));
                add(std::to_string(static_cast<unsigned>(resource.buffer->update_mode)));
            }
            for (const auto &name : resource.exports) add(name);
        }
        for (const auto token : catalog.execution_order) add(std::to_string(token));
        std::ostringstream text;
        text << std::hex << std::setw(16) << std::setfill('0') << hash;
        catalog.definition_hash = text.str();
    }

    CompiledRenderGraph CompiledRenderGraph::Create(uint64_t graph_id, std::vector<Pass> passes,
        std::vector<RenderGraphLifetimeInterval> lifetimes, std::vector<RenderGraphTransitionIntent> transitions,
        std::vector<TransientResource> transients, std::vector<Resource> resources,
        std::shared_ptr<const RenderGraphObservationCatalog> catalog)
    {
        CompiledRenderGraph graph(graph_id, std::move(passes), std::move(lifetimes),
            std::move(transitions), std::move(transients), std::move(resources));
        graph.observation_catalog_ = std::move(catalog);
        // Legacy manually-created plans prepare their catalog before publication too.
        if (!graph.observation_catalog_) (void)graph.ObservationCatalog();
        return graph;
    }

    std::shared_ptr<const RenderGraphObservationCatalog> CompiledRenderGraph::ObservationCatalog() const
    {
        if (observation_catalog_) return observation_catalog_;
        auto catalog = std::make_shared<RenderGraphObservationCatalog>();
        catalog->generation = GraphId();
        for (const auto &pass : Passes())
            if (catalog->passes.size() <= pass.id.index) catalog->passes.resize(size_t(pass.id.index) + 1);
        for (auto &entry : catalog->passes) { entry.enabled = false; entry.live = false; }
        for (std::size_t index = 0; index < Passes().size(); ++index)
        {
            const auto &pass = Passes()[index];
            RenderGraphPassDesc desc;
            desc.name = pass.name; desc.owner = pass.owner; desc.user_key = pass.user_key;
            desc.terminal = pass.terminal; desc.failure_policy = pass.failure_policy;
            auto entry = DescribeGraphPass(desc, pass.id.index + 1);
            entry.execution_index = index;
            for (const auto &use : pass.uses)
                entry.uses.push_back({std::visit([&](const auto &value) {
                    return GraphResourceId(static_cast<uint32_t>(use.handle.index()), value.resource, value.version);
                }, use.handle), use.access, use.usage, use.stage, use.scope, use.attachment_op});
            catalog->execution_order.push_back(entry.token);
            catalog->passes[pass.id.index] = std::move(entry);
        }
        FinalizeObservationCatalog(*catalog);
        observation_catalog_ = std::move(catalog);
        return observation_catalog_;
    }

    const GraphPassObservation *FindGraphPass(const RenderGraphObservationFrame &frame,
                                             std::string_view instance_id)
    {
        if (!frame.catalog) return nullptr;
        for (std::size_t i = 0; i < frame.catalog->passes.size() && i < frame.passes.size(); ++i)
            if (frame.catalog->passes[i].instance_id == instance_id) return &frame.passes[i];
        return nullptr;
    }

    std::optional<double> SumGraphGpuTimes(const RenderGraphObservationFrame &frame, std::string_view tag)
    {
        if (!frame.catalog) return std::nullopt;
        std::optional<double> sum;
        for (std::size_t i = 0; i < frame.passes.size(); ++i)
        {
            const auto &definition = frame.catalog->passes[i];
            if (!tag.empty() && std::find(definition.tags.begin(), definition.tags.end(), tag) == definition.tags.end())
                continue;
            const auto &pass = frame.passes[i];
            if (pass.gpu_availability == "unavailable" || pass.gpu_availability == "retention_expired") return std::nullopt;
            if (pass.outcome != RenderGraphPassOutcome::Executed && !pass.gpu_time_ms) continue;
            if (!pass.gpu_time_ms) return std::nullopt;
            sum = sum.value_or(0.0) + *pass.gpu_time_ms;
        }
        return sum;
    }
    std::shared_ptr<const RenderGraphObservationFrame> RenderGraphObservationCollector::Publish(
        RenderGraphObservationFrame frame, std::span<const graphics::GpuProfileTiming> timings,
        uint64_t submission_serial)
    {
        if (!frame.catalog) return WithArchive(published_);
        frame.archive.reset();
        frame.submission_serial = submission_serial;
        const bool pending = frame.gpu_coverage == "pending" && submission_serial != 0;
        if (!pending)
        {
            frame.gpu_complete = true;
            if (!submission_serial && frame.gpu_coverage == "pending") frame.gpu_coverage = "submission_failed";
        }
        if (!frame.frame_succeeded) last_failure_ = std::make_shared<const RenderGraphObservationFrame>(frame);
        pending_.push_back(std::move(frame));
        for (const auto &timing : timings)
        {
            const auto match = std::find_if(pending_.begin(), pending_.end(), [&](const auto &entry) {
                return entry.catalog->generation == timing.plan_generation && entry.cpu_frame == timing.cpu_frame &&
                       entry.submission_serial == timing.submission_serial;
            });
            if (match == pending_.end()) continue;
            if (timing.frame_complete) continue;
            const auto pass = std::find_if(match->passes.begin(), match->passes.end(), [&](const auto &entry) {
                return entry.token == timing.pass_id;
            });
            if (pass != match->passes.end() && pass->gpu_availability == "pending")
            {
                pass->gpu_time_ms = static_cast<double>(timing.nanoseconds) / 1000000.0;
                pass->gpu_availability = "available";
            }
        }
        for (const auto &timing : timings)
        {
            if (!timing.frame_complete) continue;
            const auto match = std::find_if(pending_.begin(), pending_.end(), [&](const auto &entry) {
                return entry.catalog->generation == timing.plan_generation && entry.cpu_frame == timing.cpu_frame &&
                       entry.submission_serial == timing.submission_serial;
            });
            if (match == pending_.end()) continue;
            match->gpu_complete = true; match->gpu_coverage = "complete";
            for (auto &pass : match->passes)
                if (pass.gpu_availability == "pending")
                { pass.gpu_availability = "unavailable"; match->gpu_coverage = "partial"; }
            match->gpu_scope_sum_ms = SumGraphGpuTimes(*match);
        }
        while (pending_.size() > kPendingFrameCapacity)
        {
            auto &expired = pending_.front();
            ++dropped_gpu_frames_;
            expired.gpu_complete = true; expired.gpu_coverage = "retention_expired";
            expired.dropped_gpu_frames = dropped_gpu_frames_;
            for (auto &pass : expired.passes)
                if (pass.gpu_availability == "pending") pass.gpu_availability = "retention_expired";
            const auto base = std::make_shared<const RenderGraphObservationFrame>(std::move(expired));
            Archive(base);
            if (!base->frame_succeeded && (!last_failure_ || base->cpu_frame >= last_failure_->cpu_frame))
                last_failure_ = base;
            if (!published_ || base->cpu_frame > published_->cpu_frame) published_ = base;
            pending_.pop_front();
        }
        bool published_gpu_in_batch = false;
        for (auto entry = pending_.begin(); entry != pending_.end();)
        {
            if (!entry->gpu_complete) { ++entry; continue; }
            entry->dropped_gpu_frames = dropped_gpu_frames_;
            const auto base = std::make_shared<const RenderGraphObservationFrame>(std::move(*entry));
            Archive(base);
            if (!base->frame_succeeded && (!last_failure_ || base->cpu_frame >= last_failure_->cpu_frame))
                last_failure_ = base;
            const bool measured = std::any_of(base->passes.begin(), base->passes.end(),
                [](const auto &pass) { return pass.gpu_time_ms.has_value(); });
            // A busy current ring must not hide valid delayed samples in this batch.
            if ((measured && !published_gpu_in_batch) ||
                ((!published_gpu_in_batch || measured) && (!published_ || base->cpu_frame >= published_->cpu_frame)))
            {
                published_ = base;
                published_gpu_in_batch = measured;
            }
            entry = pending_.erase(entry);
        }
        if (!published_ && !pending_.empty())
            return WithArchive(std::make_shared<const RenderGraphObservationFrame>(pending_.back()));
        return WithArchive(published_);
    }

    void RenderGraphObservationCollector::Archive(std::shared_ptr<const RenderGraphObservationFrame> frame)
    {
        const uint64_t sequence = ++archive_sequence_;
        for (size_t i = 0; i < frame->passes.size(); ++i)
        {
            const auto &pass = frame->passes[i];
            if (pass.outcome == RenderGraphPassOutcome::NotInPlan || pass.outcome == RenderGraphPassOutcome::Pending) continue;
            const auto &definition = frame->catalog->passes[i];
            const auto key = std::make_pair(definition.instance_id, pass.outcome);
            const auto found = archive_.find(key);
            if (found != archive_.end() && found->second.entry.frame->cpu_frame > frame->cpu_frame) continue;
            archive_.insert_or_assign(key, ArchivedOutcome{{frame, definition.token, pass.outcome}, sequence});
            if (archive_.size() > kArchiveCapacity)
            {
                const auto oldest = std::min_element(archive_.begin(), archive_.end(),
                    [](const auto &a, const auto &b) { return a.second.sequence < b.second.sequence; });
                archive_.erase(oldest); ++archive_evictions_;
            }
        }
    }

    std::shared_ptr<const RenderGraphObservationFrame> RenderGraphObservationCollector::WithArchive(
        const std::shared_ptr<const RenderGraphObservationFrame> &frame) const
    {
        if (!frame) return {};
        auto archive = std::make_shared<RenderGraphObservationArchive>();
        archive->evictions = archive_evictions_;
        archive->entries.reserve(archive_.size());
        for (const auto &[key, value] : archive_) archive->entries.push_back(value.entry);
        auto published = std::make_shared<RenderGraphObservationFrame>(*frame);
        published->archive = std::move(archive);
        return published;
    }

    void RenderGraphObservationCollector::Reset()
    {
        pending_.clear(); published_.reset(); last_failure_.reset(); dropped_gpu_frames_ = 0;
        archive_.clear(); archive_sequence_ = 0; archive_evictions_ = 0;
    }

}
