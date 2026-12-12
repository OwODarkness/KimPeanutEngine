#include "shader_lab.h"
#include "render_capabilities.h"
#include "frozen_ao.h"
#include "shader_lab_capture.h"
#include "shader_lab_metrics.h"
#include "shader_unit_cases.h"
#include "render/frame_context.h"
#include "render/render_graph/pipeline_compiler.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <exception>
#include <mutex>
#include <optional>
#include <utility>
#include <nlohmann/json.hpp>

namespace kpengine::render
{
    namespace
    {
        using Json = nlohmann::json;
        using Clock = std::chrono::steady_clock;
        using Plane = graphics::ReadbackPlane;
        constexpr uint32_t warmup = 16;
        constexpr size_t report_limit = 16;

        struct Delivery
        {
            uint64_t frame{}, serial{};
            uint32_t count{};
            std::array<std::optional<graphics::RenderTargetReadbackResult>, 4> results;
            bool Ready() const
            {
                for (uint32_t i = 0; i < count; ++i)
                    if (!results[i]) return false;
                return count > 0;
            }
        };

        struct DrawGraph
        {
            RenderTarget output;
            RenderGraphBindings bindings;
            RenderGraphCompileResult plan;

            bool Build(const std::string &name, std::string &error)
            {
                RenderGraphBuilder builder;
                const auto texture = builder.CreateTexture("lab.output");
                RenderGraphPassDesc pass{name};
                pass.user_key = 1;
                pass.retained_external_reads = true;
                pass.observation.instance_id = name;
                builder.AddPass(pass).Write(texture, RenderGraphUsage::ColorAttachment, RenderGraphAttachmentOp::Clear);
                const auto version = builder.CurrentVersion(texture);
                builder.ExportTexture(version, "result");
                plan = builder.Compile();
                return plan.Succeeded() && plan.graph->Passes().size() == 1 &&
                       bindings.AddTexture(version, RenderFrameResourceRole::SceneColor, &output, error);
            }
        };

        struct Timing
        {
            uint64_t frame{}, serial{}, generation{};
            double cpu{};
            std::optional<double> gpu;
        };

        struct Run
        {
            uint64_t id{};
            std::string operation, case_id, selection;
            uint64_t fixture{};
            bool candidate{}, benchmark{};
            uint32_t step{}, index{}, age{}, timing_wait{};
            uint32_t width{}, height{};
            uint64_t last_serial{}, start_epoch{};
            std::array<uint32_t, 4> roi{};
            bool MeasuresGi() const { return operation == "measure_gi"; }
            Clock::time_point start = Clock::now();
            Json report, steps = Json::array();
            std::array<std::vector<Timing>, 2> timings;
            std::shared_ptr<Delivery> delivery;
            std::string failure;
            bool IsUnit() const { return operation == "run" && !case_id.empty(); }
            bool Freezing() const { return operation == "freeze"; }
            uint32_t Samples() const { return benchmark ? 120u : 8u; }
            uint32_t Arms() const { return benchmark ? 6u : 2u; }
            bool ArmB() const { return (step % 2 != 0) != (step / 2 == 1); }
            bool SingleDraw() const { return IsUnit() || Freezing(); }
        };

        Json CaptureBoundary(const RenderGraphObservationFrame &frame, bool gi,
                             const RenderGraphExecutor *recording = nullptr)
        {
            const auto &passes = frame.catalog->passes;
            for (const auto &pass : passes)
            {
                if (pass.instance_id != (gi ? ShaderLabCapture::compose_id : ShaderLabCapture::filter_id)) continue;
                Json boundary{{"id", pass.instance_id}, {"type", pass.type_id}, {"version", pass.type_version},
                              {"root", pass.selected_root}, {"file", pass.source_file},
                              {"revision", pass.source_revision}, {"upstream", Json::array()}};
                for (const auto &edge : pass.dependencies)
                {
                    if (edge.kind != RenderGraphDependencyKind::ContentRead) continue;
                    const auto producer = std::find_if(passes.begin(), passes.end(),
                        [&](const auto &p) { return p.token == edge.producer_token; });
                    if (producer != passes.end())
                        boundary["upstream"].push_back({{"pass", producer->instance_id}, {"resource", edge.resource_id}});
                }
                for (const auto &sample : frame.passes)
                {
                    if (sample.token != pass.token) continue;
                    // The observation receives pass outcomes only when the scene graph finalizes.
                    const auto outcome = recording && pass.user_key
                        ? recording->GetOutcome(*pass.user_key) : sample.outcome;
                    boundary["executed"] = outcome == RenderGraphPassOutcome::Executed;
                    for (const auto &metric : sample.metrics)
                        if (metric.value) boundary["metrics"][metric.id] = *metric.value;
                    break;
                }
                return boundary;
            }
            return nullptr;
        }

        Json Describe(const RenderGraphObservationFrame *live)
        {
            const auto key = ShaderLabCapture::Selection(live, false);
            Json result{{"schema","render.lab.v1"}, {"unit_cases", ShaderUnitCases::Describe()},
                        {"capabilities", DescribeRenderCapabilities(live)},
                        {"gi_selection", ShaderLabCapture::Selection(live, true)},
                        {"gi_max_roi_pixels", 1000000}, {"slot",ShaderLabCapture::filter_id}, {"port","ao"}, {"inputs",{"raw.r8","gbuffer.depth","gbuffer.normal"}},
                        {"candidates",{"production","ao.radius1"}}, {"selection",key},
                        {"available",!key.empty()}, {"max_pixels",4096u * 2160u},
                        {"policies",{"quick","benchmark"}}};
            if (key.empty()) result["reason"] = "Enable raster SSAO and wait for an accepted frame";
            if (live && live->catalog)
            {
                result["source_frame"] = live->cpu_frame;
                result["ao_boundary"] = CaptureBoundary(*live, false);
                result["gi_boundary"] = CaptureBoundary(*live, true);
                result["viewport"] = {live->viewport_width, live->viewport_height};
                result["mode"] = live->mode;
                result["api"] = live->graphics_api;
                Json passes = Json::array();
                for (size_t i = 0; i < std::min(live->passes.size(), live->catalog->passes.size()); ++i)
                {
                    const auto &sample = live->passes[i];
                    if (!sample.gpu_time_ms) continue;
                    passes.push_back({{"pass", live->catalog->passes[i].instance_id},
                                      {"gpu_ms", *sample.gpu_time_ms}, {"cpu_record_ms",sample.cpu_record_ms}});
                }
                std::sort(passes.begin(), passes.end(), [](const Json &a, const Json &b){return a["gpu_ms"] > b["gpu_ms"];});
                if (passes.size() > 5) passes.erase(passes.begin() + 5, passes.end());
                result["single_frame_costs"] = std::move(passes);
            }
            return result;
        }
    }

    struct ShaderLab::Impl
    {
        enum class Phase { Idle, Capture, Upload, Draw, Result, Retiring };
        std::mutex mutex;
        std::atomic_bool busy{}, cancel{};
        std::optional<Run> queued;
        std::deque<Json> reports;
        ShaderLabProgress progress;
        std::atomic<uint32_t> submitted_draws{};
        uint64_t next_id{}, published_fixture{};
        std::string published_selection;
        Phase phase = Phase::Idle;
        Run run;
        uint64_t epoch{}, fixture{};
        std::string fixture_key;
        uint64_t fixture_frame{}, fixture_serial{};
        std::optional<double> control_floor_ms;
        FrozenAo ao;
        ShaderUnitCases unit;
        std::array<DrawGraph, 2> ao_graphs;
        DrawGraph unit_graph;
        uint32_t width{}, height{};
        bool drop_fixture{};
        bool pending_submit{};
        std::optional<std::pair<size_t,size_t>> pending_timing;

        // History changes under the command mutex. Readers can retain older versions.
        void SaveSummary(ShaderLabExperimentSummary entry)
        {
            auto history = std::make_shared<std::vector<ShaderLabExperimentSummary>>();
            history->reserve(report_limit);
            if (progress.history)
            {
                const auto &previous = *progress.history;
                const bool replace = previous.back().experiment == entry.experiment;
                auto first = previous.begin(), last = previous.end();
                if (replace) --last;
                else if (previous.size() == report_limit) ++first;
                history->insert(history->end(), first, last);
            }
            history->push_back(std::move(entry));
            progress.history = std::move(history);
        }

        void PublishProgress(const Run &active, const Json &report)
        {
            // Fold the previous arm's counter into the revision before resetting it.
            ShaderLabProgress next;
            next.revision = progress.revision + submitted_draws.exchange(0, std::memory_order_relaxed) + 1;
            next.history = progress.history;
            next.fixture = published_fixture;
            next.busy = !report.at("terminal").get<bool>();
            const bool comparison = active.operation == "run" && !active.IsUnit();
            const auto state = next.busy && cancel ? "cancelling" : report.at("state").get<std::string>();
            if (next.busy)
            {
                next.experiment = active.id;
                next.operation = active.operation;
                next.phase = state;
                next.waiting_gpu = state == "capturing";
                if (comparison || active.IsUnit())
                {
                    next.step = active.step + 1;
                    next.steps = comparison ? active.Arms() : ShaderUnitCases::StepCount(active.case_id);
                }
                if (comparison)
                {
                    next.arm = active.ArmB() ? "b" : "a";
                    next.warmup_total = warmup;
                    next.measured_total = active.Samples();
                }
            }
            progress = std::move(next);
            if (progress.history && progress.history->back().experiment == active.id &&
                progress.history->back().state == state) return;

            ShaderLabExperimentSummary entry;
            entry.experiment = active.id;
            entry.fixture = active.Freezing() ? published_fixture : active.fixture;
            entry.operation = active.operation;
            entry.initiator = report.value("initiator", "unknown");
            entry.state = state;
            if (active.IsUnit()) entry.case_id = active.case_id;
            if (comparison)
            {
                entry.candidate = active.candidate ? "ao.radius1" : "production";
                entry.policy = active.benchmark ? "benchmark" : "quick";
            }
            entry.elapsed_ms = report.value("elapsed_ms", 0.);
            entry.terminal = !progress.busy;
            if (entry.terminal)
            {
                entry.verdict = report.value("verdict", "");
                entry.reason = report.value("reason", "");
                entry.has_passed = report.contains("passed");
                entry.passed = report.value("passed", false);
                entry.report_json = std::make_shared<const std::string>(
                    report.dump(-1, ' ', false, Json::error_handler_t::replace));
            }
            SaveSummary(std::move(entry));
        }

        void Waiting(const char *state)
        {
            std::lock_guard lock(mutex);
            if (cancel) state = "cancelling";
            if (progress.waiting_gpu && progress.phase == state) return;
            progress.phase = state;
            progress.waiting_gpu = true;
            ++progress.revision;
        }

        void Publish(const char *state, bool terminal = false)
        {
            std::lock_guard lock(mutex);
            auto &report = reports.back();
            report = run.report;
            report["state"] = state;
            report["fixture"] = fixture;
            report["elapsed_ms"] = std::chrono::duration<double, std::milli>(Clock::now()-run.start).count();
            report["terminal"] = terminal;
            if (terminal)
            {
                published_fixture = fixture;
                published_selection = fixture_key;
                busy = false;
            }
            PublishProgress(run, report);
        }

        void Fail(std::string reason)
        {
            run.failure = std::move(reason);
            phase = Phase::Retiring;
        }

        void CleanupFixture(graphics::RenderBackend &backend)
        {
            for (auto &graph : ao_graphs)
            {
                graph.bindings.Clear();
                graph.output.Cleanup();
                graph.plan = {};
            }
            ao.Cleanup(backend);
            fixture = 0;
            fixture_key.clear();
            control_floor_ms.reset();
        }

        void CleanupUnit(graphics::RenderBackend &backend)
        {
            unit_graph.bindings.Clear();
            unit_graph.output.Cleanup();
            unit_graph.plan = {};
            unit.Cleanup(backend);
        }

        void Finish(graphics::RenderBackend &backend)
        {
            if (run.IsUnit()) CleanupUnit(backend);
            if (drop_fixture || (run.Freezing() && !run.failure.empty())) CleanupFixture(backend);
            if (!run.failure.empty())
            {
                run.report["reason"] = run.failure;
                run.report["passed"] = false;
            }
            phase = Phase::Idle;
            Publish(run.failure == "cancelled" ? "cancelled" : run.failure.empty() ? "completed" : "failed", true);
            run = {};
        }

        bool Enqueue(graphics::RenderBackend &backend, graphics::RenderTargetReadbackRequest request)
        {
            auto *reader = backend.GetRenderTargetReadback();
            if (!reader) return false;
            if (!run.delivery) run.delivery = std::make_shared<Delivery>();
            auto &delivery = *run.delivery;
            delivery.frame = request.frame_number;
            const auto slot = delivery.count++;
            return reader->EnqueueRenderTargetReadback(request,
                [dest=run.delivery, slot](graphics::RenderTargetReadbackResult result)
                {
                    dest->results[slot] = std::move(result);
                });
        }

        void Collect(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets);
        void CompleteArm(const std::vector<uint8_t> &pixels);
    };

    ShaderLab::ShaderLab() : impl_(std::make_unique<Impl>()) {}
    ShaderLab::~ShaderLab() = default;

    std::string ShaderLab::Execute(std::string_view operation, std::string_view arguments,
                                   const RenderGraphObservationFrame *live)
    {
        auto &state = *impl_;
        const auto reject = [](const char *reason){ return Json{{"error",reason}}.dump(); };
        std::lock_guard lock(state.mutex);
        if (operation == "describe")
        {
            auto info = Describe(live);
            info["busy"] = state.busy.load();
            info["fixture"] = state.published_fixture;
            return info.dump();
        }
        try
        {
            const auto args = Json::parse(arguments);
            if (!args.is_object()) return reject("expected_object");
            if (operation == "report")
            {
                const auto id = args.value("experiment", uint64_t{0});
                for (auto it = state.reports.rbegin(); it != state.reports.rend(); ++it)
                    if (!id || it->at("experiment") == id) return it->dump();
                return reject("unknown_experiment");
            }
            if (operation == "release" && args.contains("fixture") && args.contains("experiment"))
                return reject("ambiguous_release");
            if (operation == "release" && state.busy)
            {
                if (args.value("experiment",uint64_t{}) != state.next_id) return reject("busy");
                if (!state.cancel.exchange(true))
                {
                    auto entry = state.progress.history->back();
                    entry.state = state.progress.phase = "cancelling";
                    ++state.progress.revision;
                    state.SaveSummary(std::move(entry));
                }
                return Json{{"state","cancelling"},{"experiment",state.next_id}}.dump();
            }
            if (state.busy) return reject("busy");
            Run request;
            request.operation = operation;
            request.case_id = args.value("case_id","");
            request.fixture = args.value("fixture",uint64_t{});
            if (request.Freezing() || request.MeasuresGi())
            {
                if (args.contains("case_id") || args.contains("fixture")) return reject("invalid_case");
                request.selection = args.value("selection","");
                if (request.selection.empty() || request.selection != ShaderLabCapture::Selection(live, request.MeasuresGi()))
                    return reject("stale_selection");
                if (request.Freezing() && state.published_fixture) return reject("release_existing_fixture");
                if (request.MeasuresGi())
                {
                    size_t index = 0;
                    for (const auto *key : {"x","y","width","height"})
                    {
                        const auto value = args.at(key).get<uint64_t>();
                        if (value > UINT32_MAX) return reject("invalid_region");
                        request.roi[index++] = static_cast<uint32_t>(value);
                    }
                    const auto &[x,y,w,h] = request.roi;
                    if (!w || !h || uint64_t(w) * h > 1000000 ||
                        uint64_t(x) + w > live->viewport_width || uint64_t(y) + h > live->viewport_height)
                        return reject("invalid_region");
                }
            }
            else if (operation == "run" && request.IsUnit())
            {
                if (!ShaderUnitCases::StepCount(request.case_id) || args.contains("fixture") ||
                    args.contains("candidate") || args.contains("policy")) return reject("invalid_case");
            }
            else if (operation == "run" || operation == "release")
            {
                if (!request.fixture || request.fixture != state.published_fixture) return reject("stale_fixture");
                if (operation == "run" && state.published_selection != ShaderLabCapture::Selection(live, false))
                    return reject("stale_selection");
                const auto variant = args.value("candidate","production");
                const auto policy = args.value("policy","quick");
                if (variant != "production" && variant != "ao.radius1") return reject("unknown_candidate");
                if (policy != "quick" && policy != "benchmark") return reject("unknown_policy");
                request.candidate = variant == "ao.radius1";
                request.benchmark = policy == "benchmark";
            }
            else return reject("unknown_operation");
            const auto initiator = args.value("initiator","unknown");
            request.id = ++state.next_id;
            request.report = {{"schema","render.lab.v1"},{"experiment",request.id},{"operation",operation},
                              {"initiator",initiator},
                              {"terminal",false},{"state","queued"}};
            if (request.IsUnit()) request.report["case_id"] = request.case_id;
            if (state.reports.size() == report_limit) state.reports.pop_front();
            state.reports.push_back(request.report);
            state.queued = std::move(request);
            state.cancel = false;
            state.PublishProgress(*state.queued, state.reports.back());
            state.busy = true;
            return state.reports.back().dump();
        }
        catch (const Json::exception &) { return reject("invalid_arguments"); }
    }

    bool ShaderLab::HasWork() const { return impl_->busy.load(); }

    ShaderLabProgress ShaderLab::GetProgress() const
    {
        std::lock_guard lock(impl_->mutex);
        auto result = impl_->progress;
        const auto draws = impl_->submitted_draws.load(std::memory_order_relaxed);
        result.revision += draws;
        result.warmup = std::min(draws, result.warmup_total);
        result.measured = std::min(draws - result.warmup, result.measured_total);
        if (result.phase == "recording")
        {
            if (draws && draws >= result.warmup_total + result.measured_total)
            {
                result.phase = "waiting_gpu";
                result.waiting_gpu = true;
            }
            else if (result.measured_total)
                result.phase = draws < result.warmup_total ? "warming_up" : "measuring";
        }
        return result;
    }

    bool ShaderLab::BeginFrame(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets,
                               uint64_t epoch, bool trial, bool capture_pending)
    {
        auto &s = *impl_;
        if (!s.busy) return false;
        using Phase = Impl::Phase;
        auto &r = s.run;
        if (s.phase == Phase::Idle)
        {
            {
                std::lock_guard lock(s.mutex);
                r = std::move(*s.queued);
                s.queued.reset();
            }
            s.drop_fixture = false;
            r.report["api"] = backend.GetGraphicsAPI() == GraphicsAPIType::GRAPHICS_API_VULKAN ? "vulkan" : "opengl";
            r.start_epoch = epoch;
            r.report["epoch"] = epoch;
            r.report["build_configuration"] = KPENGINE_BUILD_CONFIGURATION;
            if (r.operation == "release")
            {
                s.drop_fixture = true;
                s.phase = Phase::Retiring;
            }
            else if (trial || capture_pending) s.Fail("Another render transaction is in progress");
            else if (!backend.GetRenderTargetReadback()) s.Fail("Native readback is unavailable");
            else if (r.Freezing() || r.MeasuresGi())
            {
                if (r.Freezing()) s.epoch = epoch;
                s.phase = Phase::Capture;
                s.Publish("armed");
            }
            else if (r.IsUnit())
            {
                try
                {
                    r.width = r.height = ShaderUnitCases::kExtent;
                    std::string error;
                    graphics::RenderTargetDesc desc{r.width,r.height};
                    desc.color_attachments = {{TextureFormat::TEXTURE_FORMAT_RGBA16F}};
                    s.unit_graph.output.Initialize(backend, desc);
                    if (!s.unit_graph.output.IsValid() || !s.unit_graph.Build(r.case_id,error) ||
                        !s.unit.Prepare(backend,assets,r.case_id,error))
                        s.Fail(error.empty() ? "Shader unit preparation failed" : error);
                    else s.phase = Phase::Draw;
                }
                catch (const std::exception &error)
                {
                    s.Fail(error.what());
                }
            }
            else
            {
                if (r.benchmark && !r.candidate) s.control_floor_ms.reset();
                r.width = s.width;
                r.height = s.height;
                r.report["selection"] = s.fixture_key;
                r.report["capture_frame"] = s.fixture_frame;
                r.report["capture_serial"] = s.fixture_serial;
                r.report["candidate"] = r.candidate ? "ao.radius1" : "production";
                r.report["policy"] = r.benchmark ? "benchmark" : "quick";
                r.report["warmup_per_arm"] = warmup;
                r.report["windows"] = Json::array();
                r.report["shader_hashes"] = {s.ao.ProgramHash(false),s.ao.ProgramHash(r.candidate)};
                s.phase = Phase::Draw;
            }
        }
        if (s.cancel)
        {
            s.drop_fixture = r.Freezing() || r.operation == "release";
            s.Fail("cancelled");
        }
        if (!r.IsUnit() && s.phase != Phase::Retiring && (r.MeasuresGi() ? r.start_epoch : s.epoch) != epoch)
        {
            s.drop_fixture = true;
            s.Fail("stale_environment");
        }
        if (++r.age > 1300 || Clock::now()-r.start > std::chrono::seconds(90)) s.Fail("timeout");
        if ((s.phase == Phase::Upload || s.phase == Phase::Result) &&
            r.delivery && r.delivery->Ready() && r.last_serial &&
            backend.GetCompletedSubmissionSerial() >= r.last_serial)
        {
            // Readback fences can signal before timestamp results reach the collector.
            if (s.phase == Phase::Result && !r.SingleDraw())
            {
                const auto &samples = r.timings[r.ArmB()];
                const bool pending = std::any_of(samples.end() - r.Samples(), samples.end(),
                    [](const Timing &sample) { return !sample.gpu; });
                if (pending && r.timing_wait++ < 8)
                {
                    if (r.timing_wait == 1) s.Waiting("waiting_timing");
                    return true;
                }
                r.timing_wait = 0;
            }
            try
            {
                s.Collect(backend, assets);
            }
            catch (const std::exception &error)
            {
                s.Fail(error.what());
            }
        }
        if (s.phase == Phase::Retiring && backend.GetCompletedSubmissionSerial() >= r.last_serial)
        {
            s.Finish(backend);
            return false;
        }
        if (s.phase == Phase::Retiring) s.Waiting("retiring");
        return s.phase != Phase::Capture;
    }

    bool ShaderLab::CaptureRequested() const { return impl_->phase == Impl::Phase::Capture; }

    void ShaderLab::Capture(graphics::RenderBackend &backend, const CompiledPipeline &pipeline,
                            const RenderGraphBindings &bindings, const RenderGraphExecutor &executor)
    {
        auto &s = *impl_;
        const auto &frame = executor.GetObservation();
        auto &r = s.run;
        ShaderLabCapture source;
        std::string error;
        if (ShaderLabCapture::Selection(&frame, r.MeasuresGi(), true) != r.selection)
            return s.Fail("stale_selection");
        if (!source.Resolve(pipeline, bindings, executor, r.MeasuresGi(), error)) return s.Fail(error);
        r.width = source.width;
        r.height = source.height;
        r.report["selection"] = r.selection;
        r.report["capture_frame"] = frame.cpu_frame;
        r.report["boundary"] = CaptureBoundary(frame, r.MeasuresGi(), &executor);
        r.report["extent"] = {r.width, r.height};
        r.report["readback_bytes"] = uint64_t(r.width) * r.height * (r.MeasuresGi() ? 16 : 14);
        s.pending_submit = true;
        for (uint32_t i = 0; i < source.count; ++i)
            if (!s.Enqueue(backend, source.reads[i])) return s.Fail("Failed to queue a required plane");
        s.phase = Impl::Phase::Upload;
        s.Publish("capturing");
    }

    void ShaderLab::Record(graphics::RenderBackend &backend, FrameContext &frame)
    {
        auto &s = *impl_;
        if (s.phase != Impl::Phase::Draw) return;
        auto &r = s.run;
        const bool b = !r.SingleDraw() && r.ArmB();
        auto &draw = r.IsUnit() ? s.unit_graph : s.ao_graphs[b];
        auto *recorder = backend.GetCommandRecorder();
        const auto number = frame.GetGlobals().frame_number;
        RenderGraphExecutor executor;
        if (!recorder || !executor.BeginFrame(*draw.plan.graph,draw.bindings,*recorder,&backend,number))
            return s.Fail("Lab graph binding validation failed: " + executor.GetDiagnostic());
        s.pending_submit = true;
        std::string error;
        const bool recorded = executor.ExecuteRenderer(
            [](const auto &){ return RenderGraphPassDisposition::Record; },
            [&](const RenderGraphPassContext &context)
            {
                if (r.IsUnit()) return s.unit.Record(frame,context.GetRecorder(),r.step,error);
                return s.ao.Record(frame,context.GetRecorder(),b && r.candidate);
            });
        const auto result = executor.Finalize();
        if (!recorded || !result.Succeeded()) return s.Fail("Shader draw rejected: " + error + result.diagnostic);
        const auto &observation = executor.GetObservation();
        const auto &sample = observation.passes.front();
        if (sample.outcome != RenderGraphPassOutcome::Executed ||
            (sample.work_available && sample.work.draw_calls_emitted != 1))
            return s.Fail("Expected exactly one executed shader draw");
        if (r.index == 0) s.Publish("recording");
        if (!r.SingleDraw() && r.index >= warmup)
        {
            auto &samples = r.timings[b];
            s.pending_timing = {b ? 1u : 0u,samples.size()};
            samples.push_back({number,0,observation.catalog->generation,sample.cpu_record_ms,{}});
        }
        ++r.index;
        if (!r.SingleDraw() && r.index < warmup + r.Samples()) return;
        if (!s.Enqueue(backend, {draw.output.GetHandle(),number,r.IsUnit() ? Plane::Rgba16F : Plane::R8}))
            return s.Fail("Shader output readback unavailable");
        s.phase = Impl::Phase::Result;
    }

    void ShaderLab::Submitted(uint64_t serial, bool accepted)
    {
        auto &s = *impl_;
        if (s.phase == Impl::Phase::Capture) return s.Fail("No eligible live pass was recorded");
        if (!s.pending_submit) return;
        s.pending_submit = false;
        if (serial) s.run.last_serial = serial;
        if (s.run.delivery) s.run.delivery->serial = serial;
        if (s.pending_timing)
        {
            auto [arm,index] = *s.pending_timing;
            s.run.timings[arm][index].serial = serial;
            s.pending_timing.reset();
        }
        if (!accepted || !serial) s.Fail("Frame submission failed");
        else if (s.phase == Impl::Phase::Draw || s.phase == Impl::Phase::Result)
            s.submitted_draws.store(s.run.index, std::memory_order_relaxed);
    }

    void ShaderLab::ConsumeTimings(std::vector<graphics::GpuProfileTiming> &timings)
    {
        auto &s = *impl_;
        if (s.phase == Impl::Phase::Idle) return;
        std::erase_if(timings,[&](const auto &t)
        {
            const auto matches = [&](const DrawGraph &draw)
            { return draw.plan.graph && t.plan_generation == draw.plan.graph->GraphId(); };
            if (!matches(s.unit_graph) && !matches(s.ao_graphs[0]) && !matches(s.ao_graphs[1])) return false;
            if (!t.frame_complete && t.pass_id == 1)
                for (auto &arm : s.run.timings)
                    for (auto it = arm.rbegin(); it != arm.rend(); ++it)
                        if (it->serial == t.submission_serial && it->frame == t.cpu_frame &&
                            it->generation == t.plan_generation)
                        {
                            it->gpu = t.nanoseconds / 1e6;
                            break;
                        }
            return true;
        });
    }

    void ShaderLab::Impl::Collect(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets)
    {
        auto delivery = std::move(run.delivery);
        for (uint32_t i = 0; i < delivery->count; ++i)
        {
            const auto &result = *delivery->results[i];
            const auto &image = result.image;
            if (!result.IsSuccess() || image.submission_serial != delivery->serial ||
                image.frame_number != delivery->frame || image.width != run.width || image.height != run.height)
                return Fail("Invalid or stale shader readback: " + result.diagnostic);
        }
        if (phase == Phase::Upload)
        {
            run.report["capture_serial"] = delivery->serial;
            if (run.MeasuresGi())
            {
                run.report["roi"] = run.roi;
                run.report["metric_origin"] = "top_left";
                run.report["space"] = "linear";
                size_t index = 0;
                for (const auto *name : {"source", "irradiance"})
                {
                    const auto &plane = delivery->results[index++]->image.native_pixels;
                    auto sample = MeasureShaderLabGi(plane, run.width, run.height, run.roi,
                                                     run.report["api"] == "opengl");
                    if (sample.is_null()) return Fail("Invalid GI plane or measurement region");
                    run.report[name] = std::move(sample);
                }
                phase = Phase::Retiring;
                return;
            }
            width = run.width;
            height = run.height;
            std::array<std::vector<uint8_t>,4> planes;
            for (size_t i = 0; i < planes.size(); ++i)
                planes[i] = std::move(delivery->results[i]->image.native_pixels);
            if (!ao.Prepare(backend,assets,width,height,planes)) return Fail("AO input upload or program preparation failed");
            for (size_t i = 0; i < ao_graphs.size(); ++i)
            {
                auto &graph = ao_graphs[i];
                graphics::RenderTargetDesc desc{width,height};
                desc.color_attachments = {{TextureFormat::TEXTURE_FORMAT_R8_UNORM}};
                graph.output.Initialize(backend,desc);
                std::string error;
                if (!graph.output.IsValid() || !graph.Build(i ? "lab.ao.b" : "lab.ao.a",error))
                    return Fail("AO replay graph preparation failed: " + error);
            }
            phase = Phase::Draw;
            return;
        }
        const auto &pixels = delivery->results[0]->image.native_pixels;
        if (run.IsUnit())
        {
            auto step = unit.Evaluate(run.step,pixels);
            step["frame"] = delivery->frame;
            step["serial"] = delivery->serial;
            const bool passed = step.at("passed").get<bool>();
            run.steps.push_back(std::move(step));
            run.report["steps"] = run.steps;
            if (!passed) return Fail("Shader output failed its analytic assertion");
            if (++run.step == ShaderUnitCases::StepCount(run.case_id))
            {
                run.report["passed"] = true;
                run.report["draws_per_step"] = 1;
                phase = Phase::Retiring;
            }
            else phase = Phase::Draw;
            run.index = 0;
            return;
        }
        CompleteArm(pixels);
    }

    void ShaderLab::Impl::CompleteArm(const std::vector<uint8_t> &pixels)
    {
        auto &r = run;
        auto error = CompareShaderLabAo(ao.Reference(),pixels,ao.Depth(),width,height);
        if (!error.at("valid").get<bool>()) return Fail("Invalid image comparison");
        const bool identical = error.at("max_code") == 0;
        r.report["metric_origin"] = r.report["api"] == "vulkan" ? "top_left" : "bottom_left";
        r.report["logical_texture_bytes"] = uint64_t(width) * height * 19;
        r.report["extent"] = {width,height};
        if (r.Freezing())
        {
            r.report["identity"] = std::move(error);
            if (!identical) return Fail("Production replay did not reproduce the live R8 reference");
            fixture = r.id;
            fixture_key = r.selection;
            fixture_frame = r.report.at("capture_frame").get<uint64_t>();
            fixture_serial = r.report.at("capture_serial").get<uint64_t>();
            r.report["passed"] = true;
            phase = Phase::Retiring;
            return;
        }
        auto &worst = r.report[r.ArmB() ? "error" : "identity"];
        if (worst.is_null() || error.at("max_code") > worst.at("max_code")) worst = error;
        if (!identical && (!r.candidate || !r.ArmB()))
        {
            drop_fixture = true;
            return Fail("R8 identity regression");
        }
        const auto &times = r.timings[r.ArmB()];
        std::vector<double> cpu, gpu;
        for (size_t i = times.size() - r.Samples(); i < times.size(); ++i)
        {
            cpu.push_back(times[i].cpu);
            if (times[i].gpu) gpu.push_back(*times[i].gpu);
        }
        auto window = ShaderLabTiming(cpu,gpu,r.Samples());
        window["max_code"] = error.at("max_code");
        window["arm"] = r.ArmB() ? "b" : "a";
        window["first_frame"] = times[times.size() - r.Samples()].frame;
        window["last_frame"] = times.back().frame;
        r.report["windows"].push_back(std::move(window));
        r.index = 0;
        if (++r.step < r.Arms())
        {
            phase = Phase::Draw;
            return;
        }
        for (size_t arm = 0; arm < 2; ++arm)
        {
            cpu.clear();
            gpu.clear();
            for (const auto &sample : r.timings[arm])
            {
                cpu.push_back(sample.cpu);
                if (sample.gpu) gpu.push_back(*sample.gpu);
            }
            r.report[arm ? "b" : "a"] = ShaderLabTiming(cpu,gpu,r.Samples() * (r.Arms()/2));
        }
        FinalizeShaderLabComparison(r.report, control_floor_ms);
        if (r.benchmark && !r.candidate && r.report.contains("aa_max_delta_ms") &&
            r.report["aa_max_delta_ms"].is_number())
            control_floor_ms = r.report["aa_max_delta_ms"].get<double>();
        phase = Phase::Retiring;
    }

    void ShaderLab::Cleanup(graphics::RenderBackend &backend)
    {
        auto &s = *impl_;
        s.CleanupFixture(backend);
        s.CleanupUnit(backend);
        std::lock_guard lock(s.mutex);
        if (s.busy && !s.reports.empty())
        {
            auto &report = s.reports.back();
            report["terminal"] = true;
            report["state"] = "cancelled";
            report["reason"] = "scene_teardown";
            s.PublishProgress(s.queued ? *s.queued : s.run, report);
        }
        s.queued.reset();
        s.run = {};
        s.pending_submit = false;
        s.pending_timing.reset();
        s.phase = Impl::Phase::Idle;
        s.published_fixture = 0;
        if (s.progress.fixture)
        {
            s.progress.fixture = 0;
            ++s.progress.revision;
        }
        s.published_selection.clear();
        s.busy = false;
    }
}
