#include "pipeline_workflow.h"
#include "pipeline_index.h"
#include "pipeline_validation.h"
#include "asset/asset_product.h"
#include "async/async_queue.h"
#include "config/path.h"
#include "resource/pipeline_processor.h"
#include "render/render_graph/pipeline_composition.h"
#include "render/render_graph/pipeline_impact.h"
#include "render/render_pass_declaration.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <set>

namespace kpengine::runtime
{
    namespace
    {
        using namespace pipeline_authoring;
        using Clock = std::chrono::steady_clock;
        std::string Hash(std::string_view bytes) { return asset::Sha256(bytes).ToHex(); }
        std::string Revision(const data::PipelineSourceBundle &bundle) { return Hash(asset::PipelineWorkspace::SourceSignature(bundle)); }
        bool Identifier(const std::string &value)
        { return !value.empty() && value.size() <= 80 && value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == std::string::npos; }
        Json Request(std::string_view text)
        {
            if (text.size() > 1024 * 1024) throw std::runtime_error("request exceeds one MiB");
            std::vector<std::set<std::string>> keys;
            auto value = Json::parse(text, [&](int depth, Json::parse_event_t event, Json &entry) {
                if (depth > 32) throw std::runtime_error("request nesting exceeds 32");
                if (event == Json::parse_event_t::object_start) keys.emplace_back();
                if (event == Json::parse_event_t::key && !keys.back().insert(entry.get<std::string>()).second) throw std::runtime_error("duplicate request key");
                if (event == Json::parse_event_t::object_end) keys.pop_back();
                return true;
            });
            const std::set<std::string> allowed{"op", "root", "context", "component", "source", "expected_revision", "ticket", "instance_parameters", "source_overlays",
                "mode", "graphics_api", "width", "height", "features", "scope", "cold", "compare_cold", "recipe", "gpu", "refresh",
                "runtime", "renderer_context", "expected_root", "expected_active_revision", "frame_budget", "memory_budget_bytes", "inject_failure", "new_ticket"};
            if (!value.is_object()) throw std::runtime_error("request must be an object");
            for (const auto &[key, unused] : value.items()) { (void)unused; if (!allowed.contains(key)) throw std::runtime_error("unknown request field: " + key); }
            return value;
        }
        data::PipelineParameter Scalar(const Json &value)
        {
            if (value.is_boolean()) return value.get<bool>();
            if (value.is_number_unsigned() && value.get<uint64_t>() > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
                throw std::runtime_error("integer parameter exceeds signed 64-bit range");
            if (value.is_number_integer()) return value.get<int64_t>();
            if (value.is_number() && std::isfinite(value.get<double>())) return value.get<double>();
            if (value.is_string() && value.get_ref<const std::string &>().size() <= 512) return value.get<std::string>();
            throw std::runtime_error("parameter must be a finite scalar (strings <=512 bytes)");
        }
        struct SourceFailure : std::runtime_error
        {
            Json diagnostics;
            explicit SourceFailure(const std::vector<data::PipelineDiagnostic> &errors)
                : std::runtime_error("source snapshot rejected"), diagnostics(Diagnostics(errors)) {}
        };
    }

    class PipelineWorkflow::Impl
    {
        using Json = pipeline_authoring::Json;
        struct Context
        {
            std::string root, revision, latest;
            std::shared_ptr<const data::PipelineSourceBundle> base;
        };
        struct Ticket
        {
            std::string context, signature, base_revision;
            Json report;
            std::shared_ptr<const data::PipelineArtifact> artifact;
        };
        struct Work
        {
            std::string id;
            pipeline_authoring::ValidationInput input;
            bool cold = false, compare = false;
        };
        struct Running { std::string id; std::future<Json> future; };
    public:
        Impl(PipelineWorkflowOptions options, render::NativePipelinePassCatalog catalog)
            : workspace_(options.source_root.empty() ? GetAssetDirectory() + "pipeline" : options.source_root,
                         options.storage_root.empty() ? GetSaveDirectory() + "render_pipeline" : options.storage_root),
              catalog_(std::make_shared<const render::NativePipelinePassCatalog>(std::move(catalog))),
              native_(Json::parse(catalog_->DescribeStatic())), abi_(Hash(native_.dump())),
              build_(options.executable_identity.empty() ? "contract-build:" __DATE__ ":" __TIME__ : options.executable_identity)
        {
            static std::atomic<uint64_t> sequence = 0;
            live_ = std::move(options.live_execute);
            session_ = Hash(std::to_string(Clock::now().time_since_epoch().count()) + ":" + std::to_string(++sequence)).substr(0, 16);
            if (!options.diagnostic_key) options.diagnostic_key = [](std::string_view value) { return data::PipelineContentHash(value); };
            cache_ = std::make_shared<pipeline_authoring::ValidationCache>(catalog_, std::move(options.diagnostic_key));
        }
        ~Impl() { for (auto &work : running_) work.future.wait(); }
        Json Execute(const Json &request)
        {
            using namespace pipeline_authoring;
            std::lock_guard lock(mutex_); Pump();
            const auto op = request.value("op", "describe");
            if (op == "activate" || op == "rollback" || (op == "status" && request.value("runtime", false)) ||
                (op == "test-recipe" && request.value("gpu", false) && live_)) return Live(request);
            if (op == "catalog")
            {
                Json result{{"native_abi", abi_}, {"build_identity", build_}, {"factory_availability", "metadata_only"}, {"contracts", native_}};
                Store("catalog/" + Hash(abi_ + build_) + ".json", result); return result;
            }
            if (op == "index") return Index(request.value("refresh", true));
            if (op == "recipes") return {{"recipes", RecipeDefinitions()}, {"gpu_trial", live_ ? "runtime_transaction_available" : "blocked_rg4_transaction"}};
            if (op == "status" || op == "discard" || op == "test-recipe") return TicketOperation(request);
            if (op != "describe" && op != "consumers" && op != "impact" && op != "validate") return Reject("operation", "unknown workflow operation");
            const auto root = workspace_.ResolveSource(request.value("root", "scene3d.renderpipeline")).generic_string();
            const auto name = request.value("context", "default");
            if (!Identifier(name)) return Reject("context", "context must be an identifier of at most 80 characters");
            auto &context = ContextFor(name, root);
            if (op == "describe" || op == "consumers")
            {
                const auto fresh = Capture(root);
                const auto revision = Revision(*fresh);
                if (context.revision != revision) Supersede(context);
                context.base = fresh; context.revision = revision; PersistContext(name, context);
                auto result = DescribeComponent(*fresh, request.value("component", ""), native_);
                auto index = Index(false);
                const auto source = request.contains("source") ? workspace_.ResolveSource(request.at("source").get<std::string>()).generic_string() : result.at("source").get<std::string>();
                result["consumers"] = Consumers(index, source); result["coverage"] = index.at("coverage");
                result["context"] = name; result["native_abi"] = abi_; result["build_identity"] = build_;
                result["active_revision"] = nullptr; result["active_state"] = "renderer_not_attached";
                if (live_)
                {
                    result["runtime"] = Json::parse(live_(Json{{"op", "status"}}.dump(), {}));
                    result["active_state"] = result["runtime"].value("status", "unavailable");
                    result["active_revision"] = result["runtime"].value("active_revision", "");
                }
                result["recipes"] = RecipeDefinitions();
                const auto prepared = resource::PreparePipelineBundle(fresh);
                if (prepared)
                {
                    const auto composed = render::ComposePipelineArtifact(prepared.artifact, *catalog_);
                    result["effective_leaves"] = Json::array();
                    if (composed) for (const auto &pass : composed.artifact->document->passes)
                    {
                        const auto selected = result.at("component").get<std::string>();
                        if (!selected.empty() && !pass.id.starts_with(selected + "/")) continue;
                        Json values = Json::object();
                        for (const auto &[key, value] : pass.parameters)
                        {
                            Json entry{{"value", std::visit([](const auto &v) { return Json(v); }, value)}};
                            const auto origin = composed.artifact->document->source_map.find(pass.pointer + "/parameters/" + key);
                            if (origin != composed.artifact->document->source_map.end()) entry["origin"] = {{"source", origin->second.source}, {"pointer", origin->second.pointer}, {"instantiation_chain", origin->second.instantiation_chain}};
                            values[key] = std::move(entry);
                        }
                        result["effective_leaves"].push_back({{"id", pass.id}, {"type", pass.type}, {"parameters", values}});
                    }
                    else result["composition_diagnostics"] = Diagnostics(composed.diagnostics);
                }
                return result;
            }
            const auto expected = request.value("expected_revision", "");
            if (expected.empty() || expected != context.revision) return Reject("stale_base", "describe the selected context and supply its base_revision");
            const auto start = Clock::now();
            const auto overlays = request.value("source_overlays", std::map<std::string, std::string>{});
            const bool experiment = !overlays.empty() || (request.contains("instance_parameters") && !request.at("instance_parameters").empty());
            if (experiment && Revision(*Capture(root)) != context.revision)
                return Reject("stale_workspace", "source closure changed after describe; refresh the base before applying an experiment overlay");
            const auto bundle = Capture(root, overlays, request.value("cold", false));
            const auto prepared = resource::PreparePipelineBundle(bundle);
            if (!prepared) { auto result = Reject("preparation", "candidate preparation failed"); result["diagnostics"] = Diagnostics(prepared.diagnostics); return result; }
            auto candidate = std::make_shared<data::PipelineArtifact>(*prepared.artifact);
            const auto parameters = request.value("instance_parameters", Json::object());
            if (!parameters.is_object() || parameters.size() > 128) return Reject("overlay", "instance_parameters must contain at most 128 scopes");
            for (const auto &[scope, values] : parameters.items())
            {
                if (!values.is_object() || values.size() > 64) return Reject("overlay", "each instance overlay must contain at most 64 parameters");
                for (const auto &[key, value] : values.items()) candidate->instance_parameters[scope][key] = Scalar(value);
            }
            candidate->overlay_source = "overlay://" + Hash(parameters.dump());
            candidate->definition_hash = Hash(candidate->definition_hash + parameters.dump());
            if (!parameters.empty() && candidate->document->schema_version != 2) return Reject("overlay", "instance overlays require schema v2");
            auto composed = render::ComposePipelineArtifact(candidate, *catalog_);
            if (!composed) { auto result = Reject("composition", "candidate public composition failed"); result["diagnostics"] = Diagnostics(composed.diagnostics); return result; }
            const auto baseline = resource::PreparePipelineBundle(context.base);
            if (!baseline) return Reject("base_preparation", "base snapshot cannot be prepared");
            auto impact = Json::parse(render::DescribePipelineChange(*baseline.artifact, *candidate, *catalog_));
            const auto index = Index(false);
            impact["covered_consumers"] = Json::object();
            for (const auto &source : impact.at("changed_sources")) impact["covered_consumers"][source.get<std::string>()] = Consumers(index, source.get<std::string>());
            impact["coverage"] = index.at("coverage");
            impact["consumer_validation"] = "selected_root_only; listed other roots require separate validation";
            const auto environment = Environment(request);
            const auto scope = request.value("scope", "scene_frame");
            if (scope != "scene_frame" && scope != "typed_graph") return Reject("scope", "unknown validation scope");
            const auto signature = Json{{"compiler", "pipeline-workflow-v1"}, {"sources", asset::PipelineWorkspace::SourceSignature(*bundle)},
                {"parameters", parameters}, {"native_catalog", native_}, {"build", build_},
                {"environment", render::PipelineEnvironmentSignature(environment)}, {"scope", scope}}.dump();
            if (op == "impact") return {{"status", "local_valid_pending_graph"}, {"impact", impact}, {"candidate_revision", Hash(signature)}, {"gpu_ready", false}};
            if (!request.value("cold", false) && !request.value("compare_cold", false) && !request.value("new_ticket", false) && !context.latest.empty())
            {
                const auto old = tickets_.find(context.latest);
                if (old != tickets_.end() && old->second.signature == signature && old->second.base_revision == expected &&
                    old->second.report.at("status") != "superseded" && old->second.report.at("status") != "discarded")
                { auto result = old->second.report; result["request_coalesced"] = true; return result; }
            }
            if (pending_.Size() + running_.size() >= 8) return Reject("busy", "bounded validation queue is full; poll or discard existing tickets");
            RetainBudget(); Supersede(context);
            const auto id = session_ + "-" + std::to_string(++serial_);
            Json report{{"ticket", id}, {"context", name}, {"root", root}, {"status", "local_valid_pending_graph"}, {"base_revision", expected},
                {"candidate_revision", Hash(signature)}, {"source_bundle_revision", bundle->revision}, {"native_abi", abi_}, {"build_identity", build_},
                {"source_mode", experiment ? "revisioned_experiment_overlay" : "workspace_source_snapshot"},
                {"impact", impact}, {"environment", {{"mode", request.value("mode", "raster")}, {"graphics_api", request.value("graphics_api", "vulkan")}, {"width", environment.width}, {"height", environment.height}, {"features", environment.features}}},
                {"validation_scope", scope}, {"gpu_ready", false}, {"gpu_trial", live_ ? "requires_runtime_preflight" : "blocked_rg4_transaction"},
                {"checks_completed", Json::array({"source_snapshot", "public_composition"})}, {"checks_pending", Json::array({"assembled_graph", "hazards", "liveness", "exports"})},
                {"source_cache", {{"parsed_sources", bundle->parsed_sources}, {"reused_sources", bundle->reused_sources}}},
                {"local_ms", std::chrono::duration<double, std::milli>(Clock::now() - start).count()},
                {"workspace_freshness", "captured_snapshot; status does not rescan files"}, {"restoration", "not_needed_active_renderer_untouched"}};
            Store("candidates/" + id + "-source.json", {{"source_bytes", bundle->source_bytes}, {"instance_parameters", parameters}, {"base_revision", expected}});
            Store("candidates/" + id + ".json", report);
            tickets_[id] = {name, signature, expected, report, composed.artifact}; context.latest = id;
            pending_.Push({id, {composed.artifact, environment, scope, signature}, request.value("cold", false), request.value("compare_cold", false)});
            Pump(); return tickets_.at(id).report;
        }
    private:
        std::shared_ptr<const data::PipelineSourceBundle> Capture(const std::string &root,
            const std::map<std::string, std::string> &overlays = {}, bool cold = false)
        {
            std::vector<data::PipelineDiagnostic> diagnostics;
            auto bundle = workspace_.Capture(root, diagnostics, overlays, cold);
            if (!bundle) throw SourceFailure(diagnostics);
            return bundle;
        }
        void Store(const std::string &path, const Json &value)
        { std::string error; if (!workspace_.Store(path, value.dump(2), error)) throw std::runtime_error("workspace persistence: " + error); }
        Json Index(bool refresh)
        {
            if (!refresh) if (const auto stored = workspace_.ReadStored("index.json"))
            {
                auto result = Json::parse(*stored);
                if (result.value("native_abi", "") == abi_ && result.value("build_identity", "") == build_)
                { result["freshness"] = "not_rechecked"; result["coverage"]["freshness"] = "snapshot_only; refresh index to discover new consumers"; return result; }
            }
            auto result = pipeline_authoring::BuildIndex(workspace_, native_, abi_, build_);
            result["coverage"]["freshness"] = "discovery_snapshot";
            Store("index.json", result); result["freshness"] = "refreshed"; return result;
        }
        static Json Consumers(const Json &index, const std::string &source)
        {
            const auto &documents = index.at("documents");
            return documents.contains(source) ? documents.at(source).at("root_consumers") : Json::array();
        }
        Context &ContextFor(const std::string &name, const std::string &root)
        {
            if (const auto found = contexts_.find(name); found != contexts_.end())
            { if (found->second.root != root) throw std::runtime_error("context is already bound to a different root"); return found->second; }
            if (contexts_.size() >= 8) throw std::runtime_error("context budget exceeded (8)");
            auto base = Capture(root);
            if (const auto stored = workspace_.ReadStored("contexts/" + name + ".json"))
            {
                const auto record = Json::parse(*stored);
                if (record.at("root") != root) throw std::runtime_error("persisted context is bound to a different root");
                const auto restored = Capture(root, record.at("source_bytes").get<std::map<std::string, std::string>>());
                if (Revision(*restored) != record.at("revision")) throw std::runtime_error("persisted base snapshot identity mismatch");
                base = restored;
            }
            return contexts_.emplace(name, Context{root, Revision(*base), {}, base}).first->second;
        }
        void PersistContext(const std::string &name, const Context &context)
        { Store("contexts/" + name + ".json", {{"root", context.root}, {"revision", context.revision}, {"source_bytes", context.base->source_bytes}}); }
        void Supersede(Context &context)
        {
            if (const auto old = tickets_.find(context.latest); old != tickets_.end() && old->second.report.at("status") != "discarded")
            { old->second.report["status"] = "superseded"; Store("candidates/" + old->first + ".json", old->second.report); }
            context.latest.clear();
        }
        void RetainBudget()
        {
            if (tickets_.size() < 16) return;
            for (auto it = tickets_.begin(); it != tickets_.end(); ++it)
            {
                bool running = false; for (const auto &work : running_) if (work.id == it->first) running = true;
                if (!running && it->second.report.at("status") != "local_valid_pending_graph") { tickets_.erase(it); return; }
            }
            throw std::runtime_error("ticket retention budget is busy");
        }
        void Pump();
        Json TicketOperation(const Json &request);
        Json Live(const Json &request)
        {
            using namespace pipeline_authoring;
            if (!live_) return Reject("runtime_unattached", "GPU transactions require a live Runtime command session");
            auto forwarded = request;
            const auto op = request.at("op").get<std::string>();
            std::shared_ptr<const data::PipelineArtifact> artifact;
            if (op == "activate" || op == "test-recipe")
            {
                if (op == "test-recipe" && request.contains("recipe"))
                {
                    auto cpu_request = request; cpu_request["gpu"] = false;
                    const auto checked = TicketOperation(cpu_request);
                    if (checked.value("status", "") == "rejected") return checked;
                }
                const auto found = tickets_.find(request.value("ticket", ""));
                if (found == tickets_.end() || found->second.report.at("status") != "graph_valid" ||
                    found->second.report.at("validation_scope") != "scene_frame")
                    return Reject("cpu_not_valid", "GPU trial requires this process's completed scene-frame validation ticket");
                artifact = found->second.artifact;
                forwarded["candidate_revision"] = found->second.report.at("candidate_revision");
                forwarded["op"] = op == "test-recipe" ? "test" : "activate";
            }
            auto result = Json::parse(live_(forwarded.dump(), std::move(artifact)));
            return result;
        }
        std::function<std::string(std::string_view, std::shared_ptr<const data::PipelineArtifact>)> live_;
        std::mutex mutex_;
        asset::PipelineWorkspace workspace_;
        std::shared_ptr<const render::NativePipelinePassCatalog> catalog_;
        Json native_;
        std::string abi_, build_, session_;
        uint64_t serial_ = 0;
        std::map<std::string, Context> contexts_;
        std::map<std::string, Ticket> tickets_;
        std::shared_ptr<pipeline_authoring::ValidationCache> cache_;
        async::AsyncQueue<Work> pending_;
        std::vector<Running> running_;
    };

    void PipelineWorkflow::Impl::Pump()
    {
        using namespace pipeline_authoring;
        for (auto it = running_.begin(); it != running_.end();)
        {
            if (it->future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { ++it; continue; }
            const auto id = it->id;
            Json result;
            try { result = it->future.get(); }
            catch (const std::exception &error) { result = Reject("worker", error.what()); }
            it = running_.erase(it);
            auto &ticket = tickets_.at(id);
            if (ticket.report.at("status") == "local_valid_pending_graph")
            {
                ticket.report.update(result);
                try { Store("candidates/" + id + ".json", ticket.report); }
                catch (const std::exception &error) { ticket.report["persistence_error"] = error.what(); }
            }
        }
        Work work;
        while (running_.size() < 2 && pending_.TryPop(work))
        {
            const auto ticket = tickets_.find(work.id);
            if (ticket == tickets_.end() || ticket->second.report.at("status") != "local_valid_pending_graph") continue;
            const auto id = work.id;
            running_.push_back({id, std::async(std::launch::async, [cache = cache_, work = std::move(work)] {
                try
                {
                    const auto start = Clock::now(); bool reused = false;
                    auto evidence = cache->Check(work.input, work.cold, reused);
                    Json result = evidence->report;
                    result["status"] = result.at("valid").get<bool>() ? "graph_valid" : "rejected";
                    result["cache"] = {{"assembled_reused", reused}, {"exact_signature_checked", true}, {"diagnostic_hash_collisions", cache->Collisions()}};
                    result["checks_completed"] = result.at("valid").get<bool>()
                        ? Json::array({"source_snapshot", "public_composition", "assembled_graph", "hazards", "liveness", "exports"})
                        : Json::array({"source_snapshot", "public_composition", "full_compile_attempt"});
                    result["checks_pending"] = result.at("valid").get<bool>() ? Json::array({"gpu_preparation", "isolated_trial", "restoration"}) : Json::array();
                    if (!result.at("valid").get<bool>()) result["checks_not_certified"] = Json::array({"assembled_graph", "hazards", "liveness", "exports"});
                    if (work.compare)
                    {
                        bool ignored = false; const auto cold = cache->Check(work.input, true, ignored);
                        const bool equal = cold->comparable == evidence->comparable;
                        result["cold_full_equivalent"] = equal;
                        if (!equal) { cache->Invalidate(work.input.signature); result["status"] = "rejected"; result["valid"] = false; result["code"] = "cache_full_mismatch"; }
                    }
                    result["worker_ms"] = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
                    return result;
                }
                catch (const std::exception &error) { return Reject("worker", error.what()); }
            })});
        }
    }

    PipelineWorkflow::Impl::Json PipelineWorkflow::Impl::TicketOperation(const Json &request)
    {
        using namespace pipeline_authoring;
        const auto id = request.value("ticket", "");
        if (!Identifier(id)) return Reject("ticket", "invalid ticket identifier");
        const auto found = tickets_.find(id);
        if (found == tickets_.end())
        {
            if (request.at("op") != "status") return Reject("historical_ticket", "only status is available after retention or process exit");
            const auto record = workspace_.ReadStored("candidates/" + id + ".json");
            if (!record) return Reject("ticket", "unknown ticket");
            auto result = Json::parse(*record); result["historical"] = true; result["gpu_ready"] = false;
            if (result.value("native_abi", "") != abi_ || result.value("build_identity", "") != build_) result["status"] = "stale_certificate";
            else if (result.at("status") == "local_valid_pending_graph") result["status"] = "interrupted";
            return result;
        }
        auto &report = found->second.report;
        if (request.at("op") == "discard")
        { report["status"] = "discarded"; Store("candidates/" + id + ".json", report); return report; }
        if (request.at("op") == "test-recipe")
        {
            if (report.at("status") != "graph_valid") return Reject("cpu_not_valid", "recipe requires completed graph validation");
            const auto name = request.value("recipe", "ssao-raster");
            Json recipe;
            for (const auto &item : RecipeDefinitions()) if (item.at("id") == name) recipe = item;
            if (recipe.is_null()) return Reject("recipe", "unknown recipe");
            const auto &environment = report.at("environment");
            if (workspace_.ResolveSource(recipe.at("root").get<std::string>()).generic_string() != report.at("root") ||
                recipe.at("mode") != environment.at("mode") || recipe.at("width") != environment.at("width") || recipe.at("height") != environment.at("height") ||
                report.at("validation_scope") != "scene_frame") return Reject("recipe_inputs", "validate the recipe root, mode and extent with scene_frame scope first");
            // Recipes require their default feature snapshot; arbitrary overrides need a distinct recipe.
            const auto expected = Environment({{"mode", recipe.at("mode")}, {"graphics_api", environment.at("graphics_api")}});
            if (Json(expected.features) != environment.at("features")) return Reject("recipe_inputs", "feature overrides do not match this recipe");
            const std::map<std::string, std::vector<std::string>> required_types{
                {"ssao-raster", {"render.ssao_estimate", "render.ssao_filter"}}, {"taa-history", {"render.temporal_aa"}},
                {"pt-branch", {"render.path_trace"}}, {"export-lease", {"render.raster_tone_map"}}};
            for (const auto &type : required_types.at(name))
            {
                bool found_leaf = false;
                for (const auto &pass : report.at("graph_summary").at("passes"))
                    if (pass.at("type") == type && pass.at("enabled").get<bool>() && pass.at("live").get<bool>() &&
                        (recipe.at("component") == "" || pass.at("id").get<std::string>().starts_with(recipe.at("component").get<std::string>() + "/"))) found_leaf = true;
                if (!found_leaf) return Reject("recipe_inputs", "recipe requires an enabled live native leaf in its selected component: " + type);
            }
            Json result{{"ticket", id}, {"candidate_revision", report.at("candidate_revision")}, {"native_abi", abi_}, {"build_identity", build_},
                {"recipe", recipe}, {"environment", environment}, {"cpu_valid", true}, {"gpu_ready", false},
                {"status", request.value("gpu", false) ? "blocked_rg4_transaction" : "cpu_valid_gpu_unverified"},
                {"required", Json::array({"asset_preflight", "candidate_owner_preparation", "isolated_history_and_AS", "capture_and_retirement_leases", "trial_restoration"})},
                {"captures", Json::array()}, {"restoration", "not_needed_active_renderer_untouched"}};
            Store("recipes/" + id + "-" + name + ".json", result); return result;
        }
        return report;
    }

    PipelineWorkflow::PipelineWorkflow(PipelineWorkflowOptions options)
        : PipelineWorkflow(std::move(options), render::CreateRenderFramePassCatalog()) {}
    PipelineWorkflow::PipelineWorkflow(PipelineWorkflowOptions options, render::NativePipelinePassCatalog catalog)
        : impl_(std::make_unique<Impl>(std::move(options), std::move(catalog))) {}
    PipelineWorkflow::~PipelineWorkflow() = default;
    std::string PipelineWorkflow::Execute(std::string_view text)
    {
        try { return impl_->Execute(Request(text)).dump(); }
        catch (const SourceFailure &error) { auto result = pipeline_authoring::Reject("source", error.what()); result["diagnostics"] = error.diagnostics; return result.dump(); }
        catch (const std::exception &error) { return pipeline_authoring::Reject("request", error.what()).dump(); }
    }
}
