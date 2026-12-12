#include "pipeline_activation.h"
#include "deferred_renderer.h"
#include "graphics/backend/common/render_backend.h"
#include "data/texture_mipmap.h"
#include "render_graph/render_graph_inspection.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <utility>

namespace kpengine::render
{
    namespace
    {
        using Json = nlohmann::json;
        using Clock = std::chrono::steady_clock;
        Json Reject(std::string_view code, std::string_view diagnostic)
        { return {{"status", "rejected"}, {"code", code}, {"diagnostic", diagnostic}}; }
        uint64_t TargetBytes(const graphics::RenderTargetDesc &desc)
        {
            uint64_t bytes = 0;
            for (const auto &color : desc.color_attachments)
                bytes += data::GetTextureMipByteCount(desc.width, desc.height, color.format);
            if (desc.depth) bytes += data::GetTextureMipByteCount(desc.width, desc.height, desc.depth->format);
            return bytes;
        }
        std::string Root(const data::PipelineArtifact &artifact)
        { return artifact.bundle ? artifact.bundle->root : artifact.document->source; }
        Json Dependencies(const data::PipelineArtifact &artifact)
        {
            Json result = Json::array();
            const auto append = [&](const data::PipelineDocument &document) {
                for (const auto &[name, dependency] : document.dependencies)
                    if (dependency.type != "render_pipeline")
                        result.push_back({document.source, name, dependency.path, dependency.type});
            };
            if (artifact.bundle) for (const auto &[source, document] : artifact.bundle->documents)
            { (void)source; append(*document); }
            else append(*artifact.document);
            return result;
        }
    }

    struct PipelineActivation::Impl
    {
        struct Request
        {
            std::string id, revision, expected, root, operation;
            std::shared_ptr<const data::PipelineArtifact> artifact;
            uint64_t epoch = 0, budget = 0;
            graphics::Extent2D extent{};
            uint32_t frames = 1;
            bool inject = false;
        };
        struct Retired { std::unique_ptr<DeferredRenderer> renderer; uint64_t serial; };
        mutable std::mutex mutex;
        uint64_t context = 0, epoch = 0, active_serial = 0, backup_serial = 0, retired_count = 0, retired_total = 0;
        std::string active_revision, active_root, backup_revision, backup_root;
        std::string preparing_id;
        std::shared_ptr<const data::PipelineArtifact> active_artifact;
        std::shared_ptr<const data::PipelineArtifact> backup_artifact;
        std::optional<Request> pending, trial;
        std::map<std::string, Json> records;
        std::deque<Retired> retired;
        std::unique_ptr<DeferredRenderer> backup;
        bool closed = true;
        bool active_accepted = false;
        uint32_t accepted_frames = 0;
        graphics::Extent2D extent{};
        Json Snapshot() const
        {
            return {{"status", closed ? "unavailable" : "runtime_attached"}, {"renderer_context", context},
                {"active_revision", active_revision}, {"active_root", active_root},
                {"last_good_revision", active_accepted ? (trial ? backup_revision : active_revision) : ""}, {"rollback_revision", backup_revision},
                {"output_accepted", active_accepted},
                {"recording_revision", trial ? trial->revision : active_revision},
                {"epoch", epoch}, {"width", extent.width}, {"height", extent.height},
                {"retired_generations", retired_count}, {"retired_total", retired_total},
                {"rollback_available", !backup_revision.empty()}, {"pending_candidate", pending ? pending->id : ""},
                {"trial_candidate", trial ? trial->id : ""}, {"history_policy", "isolated_reset_per_generation"},
                {"preparing_candidate", preparing_id},
                {"shader_policy", "pinned_prepared_catalog; shader/dependency reload requires asset preparation"}};
        }
        void Retire(std::unique_ptr<DeferredRenderer> renderer, uint64_t serial)
        {
            if (renderer) retired.push_back({std::move(renderer), serial});
            retired_count = retired.size();
        }
        void Restore(std::unique_ptr<DeferredRenderer> &active, uint64_t serial)
        {
            Retire(std::move(active), serial);
            active = std::move(backup);
            active_revision = std::exchange(backup_revision, {});
            active_root = std::exchange(backup_root, {});
            active_artifact = std::move(backup_artifact);
            active_serial = backup_serial;
        }
    };

    PipelineActivation::PipelineActivation() : impl_(std::make_unique<Impl>()) {}
    PipelineActivation::~PipelineActivation() = default;
    void PipelineActivation::Initialize(uint64_t context, std::shared_ptr<const data::PipelineArtifact> artifact)
    {
        std::lock_guard lock(impl_->mutex);
        impl_->context = context; impl_->active_artifact = std::move(artifact);
        impl_->active_root = Root(*impl_->active_artifact);
        impl_->active_revision = impl_->active_artifact->definition_hash;
        impl_->closed = false;
        impl_->active_accepted = false;
    }

    std::string PipelineActivation::Execute(std::string_view text, std::shared_ptr<const data::PipelineArtifact> artifact)
    {
        try
        {
            const auto request = Json::parse(text);
            std::lock_guard lock(impl_->mutex);
            const auto op = request.at("op").get<std::string>();
            if (op == "status")
            {
                auto result = impl_->Snapshot();
                const auto ticket = request.value("ticket", "");
                if (!ticket.empty())
                {
                    const auto found = impl_->records.find(ticket);
                    if (found == impl_->records.end()) return Reject("candidate", "unknown runtime candidate").dump();
                    result["candidate"] = found->second;
                }
                return result.dump();
            }
            if (impl_->closed || !impl_->active_artifact) return Reject("renderer", "scene renderer unavailable").dump();
            if (!impl_->active_accepted) return Reject("no_last_good_output", "wait for the startup generation's first accepted frame").dump();
            if (request.value("renderer_context", uint64_t{0}) != impl_->context)
                return Reject("context", "explicit renderer_context must match the live renderer").dump();
            if (request.value("expected_root", "") != impl_->active_root ||
                request.value("expected_active_revision", "") != impl_->active_revision)
                return Reject("stale_active", "active root or revision changed; query runtime status").dump();
            if (op != "activate" && op != "test" && op != "rollback") return Reject("operation", "unsupported runtime operation").dump();
            if (impl_->trial) return Reject("busy", "a bounded GPU trial is still running").dump();
            if (!impl_->preparing_id.empty()) return Reject("busy", "GPU preparation is in progress; poll its candidate").dump();
            if (impl_->retired_count >= 2) return Reject("retirement_busy", "await submitted-generation retirement").dump();
            Impl::Request queued;
            queued.operation = op; queued.expected = impl_->active_revision;
            queued.epoch = impl_->epoch;
            queued.extent = impl_->extent;
            queued.id = request.value("ticket", "rollback-" + std::to_string(impl_->retired_total));
            queued.frames = request.value("frame_budget", uint32_t{3});
            queued.budget = request.value("memory_budget_bytes", uint64_t{1024} * 1024 * 1024);
            queued.inject = request.value("inject_failure", false);
            if (!queued.frames || queued.frames > 120 || !queued.budget || queued.budget > uint64_t{2} * 1024 * 1024 * 1024)
                return Reject("budget", "frame budget must be 1..120; memory budget must be <=2 GiB").dump();
            if (op == "rollback")
            {
                if (impl_->backup_revision.empty()) return Reject("rollback", "no retained generation").dump();
                queued.revision = impl_->backup_revision; queued.root = impl_->backup_root;
            }
            else
            {
                if (!artifact || !artifact->document) return Reject("cpu_not_valid", "a completed immutable CPU candidate is required").dump();
                queued.artifact = std::move(artifact); queued.root = Root(*queued.artifact);
                queued.revision = request.at("candidate_revision").get<std::string>();
                if (impl_->records.contains(queued.id)) return Reject("candidate_used", "validate a new ticket for another transaction").dump();
                if (Dependencies(*impl_->active_artifact) != Dependencies(*queued.artifact))
                    return Reject("shader_epoch", "candidate changes prepared shader/dependency interfaces").dump();
            }
            if (impl_->pending)
                impl_->records[impl_->pending->id].update({{"status", "superseded"}, {"diagnostic", "newer request coalesced before GPU preparation"}});
            impl_->records[queued.id] = {{"status", "queued"}, {"candidate_id", queued.id}, {"candidate_revision", queued.revision},
                {"expected_active_revision", queued.expected}, {"operation", op}, {"epoch", queued.epoch},
                {"candidate_root", queued.root}, {"expected_root", impl_->active_root},
                {"frame_budget", queued.frames}, {"memory_budget_bytes", queued.budget},
                {"accepted_frames", 0}, {"submission_accepted", false}, {"gpu_completed", false}};
            while (impl_->records.size() > 32)
            {
                const auto found = std::find_if(impl_->records.begin(), impl_->records.end(), [&](const auto &entry) {
                    return entry.first != queued.id && (!impl_->pending || entry.first != impl_->pending->id); });
                if (found == impl_->records.end()) break;
                impl_->records.erase(found);
            }
            impl_->pending = queued;
            return impl_->records.at(queued.id).dump();
        }
        catch (const std::exception &error) { return Reject("request", error.what()).dump(); }
    }

    void PipelineActivation::BeginFrame(std::unique_ptr<DeferredRenderer> &active, graphics::RenderBackend &backend,
        graphics::Extent2D extent, uint64_t epoch, const Factory &factory)
    {
        std::unique_lock lock(impl_->mutex);
        for (auto it = impl_->retired.begin(); it != impl_->retired.end();)
        {
            if (it->serial > backend.GetCompletedSubmissionSerial()) { ++it; continue; }
            it->renderer->Cleanup(true); it = impl_->retired.erase(it); ++impl_->retired_total;
        }
        impl_->retired_count = impl_->retired.size();
        for (auto &[id, record] : impl_->records)
        {
            (void)id;
            if (record.value("gpu_completed", false)) continue;
            if (record.value("submission_accepted", false) && record.value("submission_serial", uint64_t{0}) > 0 &&
                record.value("submission_serial", uint64_t{0}) <= backend.GetCompletedSubmissionSerial())
                record["gpu_completed"] = true;
        }
        const bool changed = epoch != impl_->epoch || extent.width != impl_->extent.width || extent.height != impl_->extent.height;
        impl_->epoch = epoch; impl_->extent = extent;
        if (changed && impl_->trial)
        {
            impl_->records[impl_->trial->id].update({{"status", "superseded"}, {"restoration", "last_good_restored"}, {"diagnostic", "frame environment changed during trial"}});
            impl_->Restore(active, impl_->active_serial); impl_->trial.reset();
        }
        if (changed && impl_->backup)
        {
            impl_->Retire(std::move(impl_->backup), impl_->backup_serial);
            impl_->backup_revision.clear(); impl_->backup_root.clear();
            impl_->backup_artifact.reset();
        }
        if (!impl_->pending || impl_->trial) return;
        auto request = std::exchange(impl_->pending, std::nullopt).value();
        auto &report = impl_->records[request.id];
        if (!active || active->HasFrameRecordingFailure())
        { report.update({{"status", "rejected"}, {"diagnostic", "accepted renderer must recover before a trial"}}); return; }
        if (request.epoch != epoch || request.expected != impl_->active_revision ||
            request.extent.width != extent.width || request.extent.height != extent.height)
        { report.update({{"status", "superseded"}, {"diagnostic", "active or frame environment changed before preparation"}}); return; }
        if (impl_->retired.size() >= 2)
        { report.update({{"status", "rejected"}, {"diagnostic", "retirement budget remains busy"}}); return; }
        if (request.operation == "rollback")
        {
            if (!impl_->backup) { report["status"] = "rejected"; return; }
            impl_->Restore(active, impl_->active_serial);
            report.update({{"status", "restored"}, {"restoration", "retained_generation_restored"}, {"history", "retained_coherent_generation"}});
            return;
        }
        uint64_t bytes = 0;
        for (uint32_t i = 0; i < kRenderTargetNameCount; ++i)
            bytes += TargetBytes(RendererFrameTargets::BuildDesc(static_cast<RenderTargetName>(i), extent.width, extent.height));
        // Include both temporal banks and transient headroom; AS duplication is conservatively reserved separately.
        bytes += uint64_t{extent.width} * extent.height * 128;
        bytes += backend.GetBackendProfileCounters().ray_tracing.acceleration_structure_storage_bytes;
        report["reserved_bytes"] = bytes;
        const auto memory = backend.GetGpuStats();
        if (bytes > request.budget || (memory.local_budget_bytes && memory.local_usage_bytes &&
            bytes > *memory.local_budget_bytes - std::min(*memory.local_usage_bytes, *memory.local_budget_bytes)))
        { report.update({{"status", "rejected"}, {"diagnostic", "isolated generation exceeds candidate/OS memory budget"}}); return; }
        const auto start = Clock::now();
        std::string diagnostic;
        std::unique_ptr<DeferredRenderer> candidate;
        impl_->preparing_id = request.id;
        report["status"] = "gpu_preparing";
        lock.unlock();
        try { candidate = factory(request.artifact, diagnostic); }
        catch (const std::exception &error) { diagnostic = error.what(); }
        catch (...) { diagnostic = "candidate preparation threw an unknown exception"; }
        lock.lock();
        impl_->preparing_id.clear();
        report["prepare_ms"] = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (!candidate)
        { report.update({{"status", "rejected"}, {"diagnostic", diagnostic}, {"restoration", "active_untouched"}}); return; }
        impl_->Retire(std::move(impl_->backup), impl_->backup_serial);
        impl_->backup = std::move(active); impl_->backup_revision = impl_->active_revision;
        impl_->backup_root = impl_->active_root; impl_->backup_serial = impl_->active_serial;
        impl_->backup_artifact = impl_->active_artifact;
        active = std::move(candidate);
        if (request.inject) active->InjectNextRequiredPassFailure();
        impl_->trial = std::move(request); impl_->accepted_frames = 0;
        report.update({{"status", "trial"}, {"history", "isolated_reset"}, {"isolation", "separate_outputs_histories_shadows_and_AS"}});
    }

    void PipelineActivation::MarkPresentationSubmitted(uint64_t serial)
    {
        // A lab submission samples the retained scene without accepting a new scene frame.
        std::lock_guard lock(impl_->mutex);
        auto &last = impl_->trial && impl_->backup ? impl_->backup_serial : impl_->active_serial;
        last = std::max(last, serial);
    }

    void PipelineActivation::CompleteFrame(std::unique_ptr<DeferredRenderer> &active, bool recorded,
        bool submitted, uint64_t serial, const RenderProfileSnapshot &profile, std::optional<uint64_t> environment_epoch)
    {
        std::lock_guard lock(impl_->mutex);
        impl_->active_serial = serial;
        if (!impl_->trial)
        {
            if (recorded && submitted) impl_->active_accepted = true;
            return;
        }
        // Trial presentation also borrows the accepted bank's images.
        impl_->backup_serial = std::max(impl_->backup_serial, serial);
        auto &report = impl_->records[impl_->trial->id];
        report["last_frame"] = profile.frame_number;
        report["submission_serial"] = serial;
        report["gpu_completed"] = false;
        report["submission_accepted"] = submitted;
        report["required_recording_accepted"] = recorded;
        report["graph_definition_hash"] = profile.graph && profile.graph->catalog ? profile.graph->catalog->definition_hash : "";
        report["cpu_record_ms"] = profile.cpu_record_ms;
        report["frame_cpu_ms"] = profile.cpu_total_ms;
        if (profile.graph)
        {
            auto frame = *profile.graph;
            frame.submission_serial = serial;
            frame.mode = profile.render_graph_mode;
            frame.viewport_width = profile.viewport_width; frame.viewport_height = profile.viewport_height;
            frame.graphics_api = profile.graphics_api == GraphicsAPIType::GRAPHICS_API_VULKAN ? "vulkan" : "opengl";
            report["observation"] = Json::parse(SerializeGraphObservation(frame));
        }
        if (environment_epoch && *environment_epoch != impl_->trial->epoch)
        {
            report.update({{"status", "superseded"}, {"restoration", "last_good_restored"}, {"diagnostic", "environment changed before submission acceptance"}});
            impl_->Restore(active, serial); impl_->trial.reset(); return;
        }
        if (!recorded || !submitted)
        {
            report.update({{"status", "failed"}, {"restoration", submitted ? "last_good_restored" : "last_good_definition_restored_backend_recovery_required"},
                {"diagnostic", "required recording or submission failed"}});
            impl_->Restore(active, serial); impl_->trial.reset(); return;
        }
        report["accepted_frames"] = ++impl_->accepted_frames;
        if (impl_->trial->operation == "test" && impl_->accepted_frames < impl_->trial->frames) return;
        if (impl_->trial->operation == "test")
        {
            impl_->Restore(active, serial);
            report.update({{"status", "tested"}, {"restoration", "last_good_restored"}});
        }
        else
        {
            impl_->active_revision = impl_->trial->revision; impl_->active_root = impl_->trial->root;
            impl_->active_artifact = impl_->trial->artifact;
            report.update({{"status", "active"}, {"restoration", "rollback_generation_retained"}});
        }
        impl_->trial.reset();
    }

    const DeferredRenderer *PipelineActivation::Presentation(const DeferredRenderer *active) const
    { return impl_->trial && impl_->backup ? impl_->backup.get() : active; }
    bool PipelineActivation::IsTrial() const { return impl_->trial.has_value(); }
    void PipelineActivation::InvalidateRetainedTextureBindings()
    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->backup) impl_->backup->InvalidateRayTracingTextureBindings();
    }
    void PipelineActivation::Shutdown()
    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->pending) impl_->records[impl_->pending->id]["status"] = "cancelled";
        if (impl_->trial) impl_->records[impl_->trial->id]["status"] = "cancelled";
        impl_->pending.reset(); impl_->trial.reset(); impl_->backup.reset(); impl_->retired.clear();
        impl_->backup_artifact.reset(); impl_->active_artifact.reset();
        impl_->backup_revision.clear(); impl_->closed = true; impl_->retired_count = 0;
        impl_->active_accepted = false;
    }
}
