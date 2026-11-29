#include "pipeline_validation.h"
#include "render/render_graph/render_graph_inspection.h"
#include "render/render_pass_declaration.h"
#include "render/renderer_frame_targets.h"
#include <algorithm>
#include <chrono>

namespace kpengine::runtime::pipeline_authoring
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        void Normalize(Json &value)
        {
            if (value.is_object())
            {
                value.erase("generation"); value.erase("observation_cpu_ms");
                for (auto &[key, child] : value.items()) { (void)key; Normalize(child); }
            }
            else if (value.is_array()) for (auto &child : value) Normalize(child);
        }
    }
    Json Diagnostics(const std::vector<data::PipelineDiagnostic> &errors)
    {
        Json result = Json::array();
        for (const auto &e : errors) result.push_back({{"source", e.source}, {"pointer", e.pointer}, {"code", e.code}, {"message", e.message}});
        return result;
    }
    Json Reject(const std::string &code, const std::string &message)
    { return {{"status", "rejected"}, {"code", code}, {"message", message}, {"gpu_ready", false}}; }

    render::PipelineCompileEnvironment Environment(const Json &request)
    {
        const auto mode = request.value("mode", "raster"), api = request.value("graphics_api", "vulkan");
        if (mode != "raster" && mode != "hybrid" && mode != "path-tracing") throw std::runtime_error("unknown render mode");
        if (api != "vulkan" && api != "opengl") throw std::runtime_error("unknown graphics API");
        if (api == "opengl" && mode != "raster") throw std::runtime_error("OpenGL RT recipes are unsupported");
        render::RenderFrameConditions conditions;
        conditions.ray_tracing_path_trace = mode == "path-tracing";
        conditions.ray_query_shadow = mode == "hybrid";
        conditions.ray_tracing_blas_build = conditions.ray_tracing_tlas_build = mode != "raster";
        auto env = render::CreateRenderFrameEnvironment(conditions);
        env.width = request.value("width", 1280u); env.height = request.value("height", 720u);
        if (!env.width || !env.height || env.width > 16384 || env.height > 16384) throw std::runtime_error("extent outside 1..16384");
        env.capabilities["ray_tracing"] = env.capabilities["path_tracing"] = api == "vulkan";
        if (request.contains("features"))
        {
            if (!request.at("features").is_object()) throw std::runtime_error("features must be an object");
            for (const auto &[name, value] : request.at("features").items())
            {
                if (!env.features.contains(name) || !value.is_boolean()) throw std::runtime_error("unknown/non-boolean feature: " + name);
                env.features[name] = value.get<bool>();
            }
        }
        env.providers["fixture.hdr"] = {data::PipelineResourceKind::Texture, render::RendererFrameTargets::DescribeSceneHdr(env.width, env.height), {}, true};
        env.providers["fixture.gbuffer"] = {data::PipelineResourceKind::Texture, render::RendererFrameTargets::BuildDesc(render::RenderTargetName::GBuffer, env.width, env.height), {}, true};
        return env;
    }

    ValidationCache::ValidationCache(std::shared_ptr<const render::NativePipelinePassCatalog> catalog,
        std::function<std::string(std::string_view)> key) : catalog_(std::move(catalog)), key_(std::move(key)) {}

    std::shared_ptr<const ValidationEvidence> ValidationCache::Check(const ValidationInput &input, bool cold, bool &reused)
    {
        reused = false;
        if (cold) return Compile(input);
        const auto key = key_(input.signature);
        std::shared_future<std::shared_ptr<const ValidationEvidence>> future;
        std::shared_ptr<std::promise<std::shared_ptr<const ValidationEvidence>>> producer;
        {
            std::lock_guard lock(mutex_);
            for (const auto &entry : entries_) if (entry.key == key)
            {
                if (entry.signature == input.signature) { future = entry.future; reused = true; break; }
                ++collisions_;
            }
            if (!future.valid())
            {
                producer = std::make_shared<std::promise<std::shared_ptr<const ValidationEvidence>>>();
                future = producer->get_future().share();
                size_t bytes = input.signature.size(); for (const auto &entry : entries_) bytes += entry.signature.size();
                while (!entries_.empty() && (entries_.size() >= 32 || bytes > 32 * 1024 * 1024))
                {
                    const auto old = std::find_if(entries_.begin(), entries_.end(), [](const Entry &e) { return e.future.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
                    if (old == entries_.end()) break;
                    bytes -= old->signature.size(); entries_.erase(old);
                }
                if (bytes <= 32 * 1024 * 1024 && entries_.size() < 32) entries_.push_back({key, input.signature, future});
            }
        }
        if (producer)
        {
            try { producer->set_value(Compile(input)); }
            catch (...) { producer->set_exception(std::current_exception()); Invalidate(input.signature); }
        }
        return future.get();
    }
    void ValidationCache::Invalidate(const std::string &signature)
    { std::lock_guard lock(mutex_); std::erase_if(entries_, [&](const Entry &e) { return e.signature == signature; }); }
    uint64_t ValidationCache::Collisions() const { std::lock_guard lock(mutex_); return collisions_; }

    std::shared_ptr<const ValidationEvidence> ValidationCache::Compile(const ValidationInput &input) const
    {
        const auto start = Clock::now();
        std::shared_ptr<render::CompiledPipeline> pipeline;
        std::vector<data::PipelineDiagnostic> diagnostics;
        if (input.scope == "scene_frame")
        {
            auto result = render::CompileRenderFramePlan(input.artifact, *catalog_, input.environment);
            pipeline = std::move(result.pipeline);
            for (const auto &e : result.compilation.diagnostics) diagnostics.push_back({input.artifact->document->source, e.source_field, "scene_compile", e.message});
        }
        else
        {
            auto result = render::CompilePipelineArtifact(input.artifact, *catalog_, input.environment);
            pipeline = std::move(result.pipeline); diagnostics = std::move(result.diagnostics);
        }
        Json report{{"valid", pipeline && diagnostics.empty()}, {"diagnostics", Diagnostics(diagnostics)}, {"validation_scope", input.scope},
            {"gpu_ready", false}, {"device_capabilities", "offline_analysis_assumptions"}};
        Json complete_graph;
        if (pipeline && diagnostics.empty())
        {
            render::RenderGraphExecutor executor; executor.BeginFrame(*pipeline->compilation.graph);
            complete_graph = Json::parse(render::SerializeGraphObservation(executor.GetObservation()));
            while (!complete_graph.at("next_offset").is_null())
            {
                const auto page = Json::parse(render::SerializeGraphObservation(executor.GetObservation(), complete_graph.at("next_offset").get<uint64_t>()));
                for (const auto &pass : page.at("passes")) complete_graph["passes"].push_back(pass);
                complete_graph["next_offset"] = page.at("next_offset");
            }
            Json leaves = Json::array();
            for (const auto &pass : complete_graph.at("passes")) leaves.push_back({{"id", pass.at("id")}, {"type", pass.at("type")},
                {"enabled", pass.at("enabled")}, {"live", pass.at("live")}, {"source", pass.at("source")}});
            report["graph_summary"] = {{"pass_count", complete_graph.at("pass_count")}, {"resource_count", complete_graph.at("resource_count")}, {"passes", leaves}};
            report["compatibility_hash"] = pipeline->compatibility_hash;
        }
        auto comparable = report; comparable["complete_graph"] = std::move(complete_graph); Normalize(comparable);
        report["compile_ms"] = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        return std::make_shared<const ValidationEvidence>(ValidationEvidence{std::move(report), comparable.dump()});
    }

    Json RecipeDefinitions()
    {
        Json recipes = Json::array();
        const auto add = [&](const char *id, const char *root, const char *component, const char *mode, Json probes, const char *history) {
            recipes.push_back({{"id", id}, {"root", root}, {"component", component}, {"mode", mode}, {"fixture", "level/r7_raster_fixture.level"},
                {"camera", "fixture_startup_camera"}, {"width", 1280}, {"height", 720}, {"warmup_frames", 16}, {"sample_frames", 8},
                {"probes", probes}, {"history_policy", history}, {"asset_preflight", "required_before_gpu_trial"},
                {"gpu_trial", "blocked_rg4_transaction"}, {"acceptance", "CPU contracts only until isolated trial and restoration are available"}});
        };
        add("ssao-raster", "raster.renderpipeline", "raster/ssao", "raster", Json::array({"scene_color", "screen_space_ao_raw", "screen_space_ao_filtered"}), "isolated trial; no shared history mutation");
        add("taa-history", "raster.renderpipeline", "raster/taa", "raster", Json::array({"scene_color", "motion_vectors"}), "isolate history; camera-cut reset and recovery required");
        add("pt-branch", "path_tracing.renderpipeline", "path_tracing", "path-tracing", Json::array({"scene_color"}), "isolate PT history and AS side effects");
        add("export-lease", "scene3d.renderpipeline", "", "raster", Json::array({"scene_color"}), "retain capture/presentation leases through completion");
        return recipes;
    }
}
