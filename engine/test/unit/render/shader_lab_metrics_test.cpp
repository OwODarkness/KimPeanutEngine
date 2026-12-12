#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <vector>

#include "render/render_graph/render_graph_observation.h"
#include "render/shader_lab/shader_lab.h"
#include "render/shader_lab/shader_lab_metrics.h"
#include "render/shader_lab/shader_unit_cases.h"
#include "data/shader.h"
#include "data/texture_mipmap.h"
#include "support/fake_render_backend.h"

namespace
{
    using namespace kpengine::render;

    RenderGraphObservationFrame LabFrame(std::initializer_list<const char *> types)
    {
        auto catalog = std::make_shared<RenderGraphObservationCatalog>();
        RenderGraphObservationFrame frame;
        frame.catalog = catalog;
        frame.graphics_api = "vulkan";
        frame.mode = "deferred";
        frame.cpu_frame = 17;
        frame.submission_serial = 23;
        frame.frame_succeeded = true;
        for (const auto type : types)
        {
            auto &pass = catalog->passes.emplace_back();
            pass.token = static_cast<uint32_t>(catalog->passes.size());
            pass.type_id = type;
            pass.instance_id = pass.type_id == "render.ssao_filter"
                ? "raster/ssao/ssao_filter" : "test/" + pass.type_id;
            pass.selected_root = "pipeline/gi5.renderpipeline";
            auto &sample = frame.passes.emplace_back();
            sample.token = pass.token;
            sample.outcome = RenderGraphPassOutcome::Executed;
        }
        return frame;
    }

    nlohmann::json LabCapabilities(const RenderGraphObservationFrame *frame)
    {
        return nlohmann::json::parse(ShaderLab{}.Execute("describe", "{}", frame)).at("capabilities");
    }

    TEST(ShaderLabMetrics, CapabilitiesDistinguishMissingOrRejectedFramesFromAbsentFeatures)
    {
        auto frame = LabFrame({"render.raster_tone_map"});
        const auto valid = LabCapabilities(&frame);
        EXPECT_EQ(valid.at("schema"), "render.capabilities.v1");
        EXPECT_EQ(valid.at("frame"), 17);
        EXPECT_EQ(valid.at("frame_valid"), true);
        EXPECT_EQ(valid.at("features").at("rtgi").at("active"), false);

        const auto unknown = [](const RenderGraphObservationFrame *source, const char *reason)
        {
            const auto invalid = LabCapabilities(source);
            EXPECT_EQ(invalid.at("frame_valid"), false);
            const auto &gi = invalid.at("features").at("rtgi");
            EXPECT_TRUE(gi.at("active").is_null());
            EXPECT_EQ(gi.at("reason"), reason);
        };
        unknown(nullptr, "no_frame");
        frame.frame_succeeded = false;
        unknown(&frame, "frame_failed");
        frame.frame_succeeded = true;
        frame.submission_serial = 0;
        unknown(&frame, "frame_not_submitted");
    }

    TEST(ShaderLabMetrics, CandleDiscoveryAndReadbackRejectLeaksAndWrongControls)
    {
        using namespace kpengine;
        constexpr auto id = "particles.candle";
        const auto lab = nlohmann::json::parse(ShaderLab{}.Execute("describe", "{}", nullptr));
        const auto &cases = lab.at("unit_cases");
        const auto found = std::find_if(cases.begin(), cases.end(), [](const auto &item) {
            return item.at("case_id") == "particles.candle";
        });
        ASSERT_NE(found, cases.end());
        EXPECT_EQ(found->at("program"), "particles.shader");
        EXPECT_EQ(found->at("steps"), 5);
        const auto probe = std::make_shared<test::BackendProbe>();
        test::FakeBackend backend(probe);
        ShaderUnitCases unit;
        data::ShaderData vertex{}, fragment{};
        vertex.stage = ShaderStage::SHADER_STAGE_VERTEX;
        fragment.stage = ShaderStage::SHADER_STAGE_FRAGMENT;
        vertex.api = fragment.api = backend.GetGraphicsAPI();
        std::string error;
        ASSERT_TRUE(unit.Prepare(backend, vertex, fragment, id, error)) << error;

        constexpr auto extent = ShaderUnitCases::kExtent;
        constexpr auto center = extent * extent / 2;
        std::array<uint8_t, extent * extent * 8> pixels{};
        const auto write = [&](size_t pixel, float r, float g, float b, float a = 1.f) {
            const std::array half{data::FloatToHalf(r), data::FloatToHalf(g),
                                  data::FloatToHalf(b), data::FloatToHalf(a)};
            std::memcpy(pixels.data() + pixel * sizeof(half), half.data(), sizeof(half));
        };
        for (size_t i = 0; i < extent * extent; ++i) write(i, 0, 0, 0);
        EXPECT_EQ(unit.Evaluate(4, pixels).at("passed"), true);
        EXPECT_EQ(unit.Evaluate(0, pixels).at("reason"), "additive_profile_mismatch");
        write(center, 5, 2, 1);
        EXPECT_EQ(unit.Evaluate(1, pixels).at("passed"), true);
        EXPECT_EQ(unit.Evaluate(4, pixels).at("reason"), "depth_leak");
        EXPECT_EQ(unit.Evaluate(2, pixels).at("reason"), "expected_blue_rim_and_darker_core");
        write(center, 0, 0, 0.125f);
        write(center - 1, 0, 0, 0.5f);
        write(center + 1, 0, 0, 0.5f);
        EXPECT_EQ(unit.Evaluate(2, pixels).at("passed"), true);
        write(0, 1, 0, 0);
        EXPECT_EQ(unit.Evaluate(2, pixels).at("reason"), "sprite_corner_leak");
        write(0, 0, 0, 0, 0);
        EXPECT_EQ(unit.Evaluate(2, pixels).at("reason"), "alpha_mismatch");
        unit.Cleanup(backend);
        EXPECT_EQ(probe->mesh_destroy_count, 2);
        EXPECT_EQ(probe->pipeline_destroy_count, 1);
    }

    TEST(ShaderLabMetrics, ParticlesReportOnlySubmittedSamples)
    {
        auto frame = LabFrame({"render.particles"});
        frame.viewport_width = 1920;
        frame.viewport_height = 1080;
        frame.cpu_scope_sum_ms = 2.0;
        frame.gpu_scope_sum_ms = 8.0;
        frame.passes[0].cpu_time_ms = 0.125;
        frame.passes[0].gpu_time_ms = 0.25;
        frame.passes[0].gpu_availability = "available";
        frame.passes[0].metrics = {{"particle_draws", 1}, {"particle_instances", 18},
                                   {"particle_live", 24}, {"particle_bytes", 576},
                                   {"particle_sequence", 2}, {"particle_tick", 120}};
        const auto capabilities = LabCapabilities(&frame);
        EXPECT_EQ(capabilities.at("submission_serial"), 23);
        EXPECT_EQ(capabilities.at("viewport_width"), 1920);
        EXPECT_EQ(capabilities.at("viewport_height"), 1080);
        const auto observed = [&] { return LabCapabilities(&frame).at("features").at("particles"); };
        const auto &particles = capabilities.at("features").at("particles");
        EXPECT_EQ(particles.at("active"), true);
        EXPECT_EQ(particles.at("particle_tick"), 120);
        EXPECT_EQ(particles.at("particle_sequence"), 2);
        EXPECT_EQ(particles.at("particle_instances"), 18);
        EXPECT_EQ(particles.at("particle_live"), 24);
        EXPECT_EQ(particles.at("particle_culled"), 6);
        EXPECT_EQ(particles.at("particle_upload_bytes"), 576);
        EXPECT_EQ(particles.at("particle_visible_ratio"), 0.75);
        EXPECT_EQ(particles.at("particle_cpu_ms"), 0.125);
        EXPECT_EQ(particles.at("particle_gpu_ms"), 0.25);
        EXPECT_EQ(particles.at("particle_cpu_graph_ratio"), 0.0625);
        EXPECT_EQ(particles.at("particle_gpu_graph_ratio"), 0.03125);
        frame.submission_serial = 0;
        const auto rejected = observed();
        for (const auto *key : {"active", "particle_draws", "particle_cpu_ms", "particle_gpu_ms",
                                "particle_upload_bytes", "particle_culled", "particle_visible_ratio"})
            EXPECT_TRUE(rejected.at(key).is_null()) << key;
    }

    TEST(ShaderLabMetrics, RepresentativeCandleRequiresSubmittedTelemetry)
    {
        auto frame = LabFrame({"render.particles"});
        const auto observed = [&] { return LabCapabilities(&frame).at("features").at("particles"); };
        auto &metrics = frame.passes[0].metrics;
        metrics = {{"particle_instances", 60}, {"particle_draws", 1}};
        const auto absent = observed();
        metrics.insert(metrics.end(), {{"candle_tick", 180}, {"candle_sequence", 3},
            {"candle_tip_dx", -0.012}, {"candle_tip_dy", 0.11}, {"candle_tip_dz", 0.004},
            {"candle_size", 0.048}, {"candle_brightness", 1.2}});
        const auto submitted = observed();
        EXPECT_EQ(submitted.at("particle_instances"), 60);
        EXPECT_TRUE(submitted.at("particle_tick").is_null());
        EXPECT_TRUE(submitted.at("particle_sequence").is_null());
        frame.submission_serial = 0;
        const auto rejected = observed();
        for (const auto &metric : metrics)
        {
            if (!metric.id.starts_with("candle_")) continue;
            EXPECT_TRUE(absent.at(metric.id).is_null());
            EXPECT_EQ(submitted.at(metric.id), *metric.value);
            EXPECT_TRUE(rejected.at(metric.id).is_null());
        }
    }

    TEST(ShaderLabMetrics, ParticlesDistinguishMissingMeasurementsAndIdleWork)
    {
        auto frame = LabFrame({"render.particles"});
        auto &pass = frame.passes.front();
        pass.metrics = {{"particle_live", 0}, {"particle_instances", 0}, {"particle_bytes", 0}};
        pass.cpu_time_ms = 0.0;
        frame.cpu_scope_sum_ms = 0.0;
        const auto idle = LabCapabilities(&frame).at("features").at("particles");
        EXPECT_EQ(idle.at("particle_cpu_ms"), 0.0);
        EXPECT_EQ(idle.at("particle_culled"), 0);
        EXPECT_EQ(idle.at("particle_upload_bytes"), 0);
        EXPECT_EQ(idle.at("particle_gpu_availability"), "pending");
        for (const auto *key : {"particle_visible_ratio", "particle_cpu_graph_ratio",
                                "particle_gpu_ms", "particle_gpu_graph_ratio"})
            EXPECT_TRUE(idle.at(key).is_null()) << key;

        pass.cpu_time_ms.reset();
        pass.gpu_availability = "unavailable";
        pass.metrics.clear();
        const auto unknown = LabCapabilities(&frame).at("features").at("particles");
        EXPECT_TRUE(unknown.at("particle_cpu_ms").is_null());
        EXPECT_TRUE(unknown.at("particle_gpu_ms").is_null());
        EXPECT_TRUE(unknown.at("particle_culled").is_null());
        EXPECT_TRUE(unknown.at("particle_upload_bytes").is_null());
    }

    TEST(ShaderLabMetrics, CapabilitiesSeparateSelectableFilterFromExecutionAndReportClusterAdmission)
    {
        auto frame = LabFrame({"render.ssao_filter", "render.deferred_lighting"});
        frame.passes[0].outcome = RenderGraphPassOutcome::SkippedDependency;
        frame.passes[1].metrics = {{"clustered_lighting", 1}, {"admitted_lights", 1024},
                                   {"light_admission_omitted", 1}};
        const auto lab = nlohmann::json::parse(ShaderLab{}.Execute("describe", "{}", &frame));
        EXPECT_EQ(lab.at("available"), true);
        const auto &features = lab.at("capabilities").at("features");
        EXPECT_EQ(features.at("ssao").at("active"), false);
        const auto &clustered = features.at("clustered_lighting");
        EXPECT_EQ(clustered.at("active"), true);
        EXPECT_EQ(clustered.at("admitted_lights"), 1024);
        EXPECT_EQ(clustered.at("light_admission_omitted"), 1);
        frame.passes[0].outcome = RenderGraphPassOutcome::Executed;
        frame.passes[1].metrics.clear();
        const auto changed = LabCapabilities(&frame).at("features");
        EXPECT_EQ(changed.at("ssao").at("active"), true);
        EXPECT_TRUE(changed.at("clustered_lighting").at("active").is_null());
        std::swap(frame.passes[0], frame.passes[1]);
        EXPECT_EQ(LabCapabilities(&frame).at("frame_valid"), false);
    }

    TEST(ShaderLabMetrics, ManyLightsRequiresAnActiveSamplerRatherThanARequest)
    {
        auto frame = LabFrame({"render.deferred_lighting"});
        const auto many = [&] { return LabCapabilities(&frame).at("features").at("many_lights"); };
        EXPECT_TRUE(many().at("active").is_null());
        frame.passes[0].metrics = {{"many_lights_requested", 1}, {"many_lights_active", 0},
                                    {"many_lights_fallback", 4}};
        EXPECT_EQ(many().at("active"), false);
        EXPECT_EQ(many().at("fallback"), 4);
        frame.passes[0].metrics = {{"many_lights_active", 1}, {"many_lights_dense_clusters", 42},
                                    {"many_lights_slice_clusters", 5}};
        EXPECT_EQ(many().at("active"), true);
        EXPECT_EQ(many().at("dense_clusters"), 42);
        EXPECT_EQ(many().at("slice_clusters"), 5);
    }

    TEST(ShaderLabMetrics, CapabilitiesRequireEffectiveWorldGiAndExecutedQuery)
    {
        auto frame = LabFrame({"render.world_trace", "render.world_query", "render.ssgi_compose"});
        frame.passes[0].metrics = {{"world_active", 1}, {"world_initialized", 512}, {"world_dirty", 128}};
        frame.passes[2].metrics = {{"gi_requested_mode", 3}, {"gi_effective_mode", 3}, {"gi_fallback_reason", 0}};
        const auto rtgi = [&] { return LabCapabilities(&frame).at("features").at("rtgi"); };
        EXPECT_EQ(rtgi().at("active"), true);
        EXPECT_EQ(rtgi().at("display_name"), "Aurora GI");
        EXPECT_EQ(rtgi().at("world_initialized"), 512);
        EXPECT_EQ(rtgi().at("world_dirty"), 128);
        frame.passes[0].metrics.clear();
        EXPECT_TRUE(rtgi().at("active").is_null());
        frame.passes[0].metrics = {{"world_active", 1}};
        frame.passes[1].outcome = RenderGraphPassOutcome::SkippedDependency;
        EXPECT_EQ(rtgi().at("active"), false);
        frame.passes[1].outcome = RenderGraphPassOutcome::Executed;
        frame.passes[2].metrics = {{"gi_requested_mode", 3}, {"gi_effective_mode", 2}, {"gi_fallback_reason", 3}};
        const auto fallback = LabCapabilities(&frame).at("features");
        EXPECT_EQ(fallback.at("rtgi").at("active"), false);
        EXPECT_EQ(fallback.at("rtgi").at("gi_requested_mode"), 3);
        EXPECT_EQ(fallback.at("rtgi").at("gi_effective_mode"), 2);
        EXPECT_EQ(fallback.at("rtgi").at("gi_fallback_reason"), 3);
        EXPECT_EQ(fallback.at("screen_gi").at("active"), true);
    }

    TEST(ShaderLabMetrics, CapabilitiesDistinguishPathTracingFromHybridShadows)
    {
        auto frame = LabFrame({"render.path_trace"});
        frame.mode = "path_tracing";
        const auto pt = LabCapabilities(&frame).at("features");
        EXPECT_EQ(pt.at("path_tracing").at("active"), true);
        EXPECT_EQ(pt.at("ray_query_shadows").at("active"), false);

        frame = LabFrame({"render.gi_lighting"});
        frame.mode = "hybrid_ray_query";
        frame.passes[0].metrics = {{"clustered_lighting", 0}};
        const auto hybrid = LabCapabilities(&frame).at("features");
        EXPECT_EQ(hybrid.at("path_tracing").at("active"), false);
        EXPECT_EQ(hybrid.at("ray_query_shadows").at("active"), true);
        EXPECT_EQ(hybrid.at("clustered_lighting").at("active"), false);
        EXPECT_EQ(hybrid.at("rtgi").at("active"), false);
    }

    using GiPixel = std::array<uint16_t, 4>;

    std::span<const uint8_t> GiBytes(std::span<const GiPixel> pixels)
    {
        return {reinterpret_cast<const uint8_t *>(pixels.data()), pixels.size_bytes()};
    }

    TEST(ShaderLabMetrics, MeasuresNativeLinearGiInTopLeftCoordinatesForBothRowOrders)
    {
        constexpr uint16_t one = 0x3c00, two = 0x4000, nan = 0x7e00;
        constexpr GiPixel red{one, 0, 0, nan}, green{0, one, 0, nan}, blue{0, 0, one, nan};
        constexpr GiPixel hdr{two, two, two, nan}, outside{nan, nan, nan, nan};
        constexpr std::array top_down{outside, outside, outside, outside, red, green, outside, blue, hdr};
        constexpr std::array bottom_up{outside, blue, hdr, outside, red, green, outside, outside, outside};
        const auto report = MeasureShaderLabGi(GiBytes(top_down), 3, 3, {1, 1, 2, 2}, false);
        ASSERT_FALSE(report.is_null());
        EXPECT_EQ(report, MeasureShaderLabGi(GiBytes(bottom_up), 3, 3, {1, 1, 2, 2}, true));
        EXPECT_EQ(report.at("extent"), nlohmann::json::array({3, 3}));
        EXPECT_EQ(report.at("pixels"), 4);
        EXPECT_EQ(report.at("worst_xy"), nlohmann::json::array({2, 2}));
        EXPECT_NEAR(report.at("mean").get<double>(), .75, 1e-12);
        EXPECT_NEAR(report.at("p95").get<double>(), 1.80728, 1e-12);
        EXPECT_NEAR(report.at("max").get<double>(), 2., 1e-12);
        const auto single = MeasureShaderLabGi(GiBytes(top_down), 3, 3, {1, 2, 1, 1}, false);
        EXPECT_DOUBLE_EQ(single.at("p95").get<double>(), .0722);
    }

    TEST(ShaderLabMetrics, GiPeakUsesFirstDisplayPixelAndRejectsInvalidRgb)
    {
        std::array<GiPixel, 6> plane{};
        const auto measure = [&] { return MeasureShaderLabGi(GiBytes(plane), 3, 2, {1, 0, 2, 2}, true); };
        EXPECT_EQ(measure().at("worst_xy"), nlohmann::json::array({1, 0}));
        for (const GiPixel bad : {GiPixel{0xbc00, 0x4400, 0, 0}, GiPixel{0, 0x7c00, 0, 0},
                                  GiPixel{0, 0, 0x7e00, 0}})
        {
            plane[2] = bad;
            EXPECT_TRUE(measure().is_null());
        }
    }

    TEST(ShaderLabMetrics, RejectsInvalidNativeGiExtentsAndBoundsScratch)
    {
        constexpr std::array<uint8_t, 9> bytes{};
        const auto whole = std::span(bytes).first<8>();
        EXPECT_TRUE(MeasureShaderLabGi({}, 0, 1, {0, 0, 1, 1}, false).is_null());
        EXPECT_TRUE(MeasureShaderLabGi(bytes, 1, 1, {0, 0, 1, 1}, false).is_null());
        EXPECT_TRUE(MeasureShaderLabGi(whole, 1, 2, {0, 0, 1, 1}, false).is_null());
        EXPECT_TRUE(MeasureShaderLabGi(whole, 1, 1, {0, 0, 0, 1}, false).is_null());
        EXPECT_TRUE(MeasureShaderLabGi(whole, 1, 1, {UINT32_MAX, 0, 2, 1}, true).is_null());
        EXPECT_TRUE(MeasureShaderLabGi(whole, 1, 1, {0, UINT32_MAX, 1, 2}, true).is_null());
        const std::vector<uint8_t> large(1001 * 1000 * 8);
        EXPECT_TRUE(MeasureShaderLabGi(large, 1001, 1000, {0, 0, 1001, 1000}, false).is_null());
    }

    TEST(ShaderLabMetrics, CountsBothSidesOfSilhouetteWithoutWrappingRows)
    {
        constexpr std::array<uint8_t, 6> reference{10, 20, 30, 40, 50, 60};
        constexpr std::array<uint8_t, 6> candidate{0, 20, 50, 40, 50, 60};
        constexpr std::array depth{0.2f, 0.3f, 0.999999f, 0.2f, 0.3f, 1.f};
        const auto report = CompareShaderLabAo(reference, candidate, depth, 3, 2);
        ASSERT_TRUE(report.at("valid").get<bool>());
        EXPECT_EQ(report.at("pixels"), 6);
        EXPECT_EQ(report.at("changed"), 2);
        EXPECT_EQ(report.at("foreground_pixels"), 4);
        EXPECT_EQ(report.at("foreground_changed"), 1);
        EXPECT_EQ(report.at("edge_pixels"), 4);
        EXPECT_EQ(report.at("edge_changed"), 1);
        EXPECT_EQ(report.at("mean_code"), 5);
        EXPECT_DOUBLE_EQ(report.at("p95_code").get<double>(), 17.5);
        EXPECT_EQ(report.at("max_code"), 20);
        EXPECT_EQ(report.at("worst").at("x"), 2);
        EXPECT_EQ(report.at("worst").at("y"), 0);
        EXPECT_EQ(report.at("worst").at("reference"), 30);
        EXPECT_EQ(report.at("worst").at("candidate"), 50);
    }

    TEST(ShaderLabMetrics, MissingSupportOrInputCannotProduceAPerfectScore)
    {
        constexpr std::array<uint8_t, 1> white{255};
        constexpr std::array sky{1.f};
        const auto unchanged = CompareShaderLabAo(white, white, sky, 1, 1);
        EXPECT_EQ(unchanged.at("max_code"), 0);
        EXPECT_TRUE(unchanged.at("edge_mean_code").is_null());
        EXPECT_TRUE(unchanged.at("foreground_max_code").is_null());
        EXPECT_TRUE(unchanged.at("reference_edge_gain").is_null());
        EXPECT_TRUE(unchanged.at("worst").is_null());
        EXPECT_TRUE(unchanged.at("worst_detail").is_null());
        const auto bad_size = CompareShaderLabAo(white, white, sky, UINT32_MAX, UINT32_MAX);
        EXPECT_FALSE(bad_size.at("valid").get<bool>());
        EXPECT_TRUE(bad_size.at("max_code").is_null());
        EXPECT_EQ(CompareShaderLabAo(white, {}, sky, 1, 1).at("reason"), "extent_mismatch");
        constexpr std::array invalid{std::numeric_limits<float>::quiet_NaN()};
        EXPECT_EQ(CompareShaderLabAo(white, white, invalid, 1, 1).at("reason"), "invalid_depth");
    }

    TEST(ShaderLabMetrics, LostContactLineFailsLocalDetailDespiteZeroGlobalP95)
    {
        constexpr uint32_t width = 1280, height = 720;
        std::vector<uint8_t> reference(width * height, 255);
        const auto erased = reference;
        const std::vector<float> depth(width * height, 0.5f);
        for (uint32_t y = 260; y < 460; ++y)
            reference[y * width + 639] = reference[y * width + 640] = 191;

        const auto report = CompareShaderLabAo(reference, erased, depth, width, height);
        EXPECT_EQ(report.at("changed"), 400);
        EXPECT_EQ(report.at("edge_pixels"), 0);
        EXPECT_EQ(report.at("max_code"), 64);
        EXPECT_EQ(report.at("p95_code"), 0);
        EXPECT_NEAR(report.at("mean_code").get<double>(), 1.0 / 36, 1e-12);
        EXPECT_EQ(report.at("reference_edge_gain"), 0);
        EXPECT_EQ(report.at("worst_detail").at("reference_edge_gain"), 0);
        EXPECT_EQ(report.at("worst").at("x"), 639);
        EXPECT_EQ(report.at("worst").at("y"), 260);
        EXPECT_EQ(report.at("gradient_pairs"), (width - 1) * height + width * (height - 1));
    }

    TEST(ShaderLabMetrics, MeasuresContrastAcrossTileSeamsAndSeparatesUniformOffsets)
    {
        std::array<uint8_t, 17> reference{}, half{}, offset{};
        std::array<float, 17> depth{};
        reference.back() = 100;
        half.back() = 50;
        offset.fill(10);
        offset.back() = 110;
        const auto blurred = CompareShaderLabAo(reference, half, depth, 17, 1);
        EXPECT_EQ(blurred.at("reference_edge_gain"), 0.5);
        EXPECT_EQ(blurred.at("worst_detail").at("x"), 0);
        const auto shifted = CompareShaderLabAo(reference, offset, depth, 17, 1);
        EXPECT_EQ(shifted.at("reference_edge_gain"), 1);
        EXPECT_EQ(shifted.at("changed"), 17);
        EXPECT_EQ(shifted.at("gradient_rms_code"), 0);
        EXPECT_TRUE(shifted.at("worst_detail").is_null());
    }

    TEST(ShaderLabMetrics, InterpolatesTheMedianAndRetainsNoisyTails)
    {
        constexpr std::array cpu{2., 3., 0., 1.};
        constexpr std::array gpu{1., 41., 1., 1.};
        const auto report = ShaderLabTiming(cpu, gpu, 4);
        EXPECT_TRUE(report.at("complete").get<bool>());
        EXPECT_EQ(report.at("cpu_p50_ms"), 1.5);
        EXPECT_NEAR(report.at("cpu_p95_ms").get<double>(), 2.85, 1e-12);
        EXPECT_EQ(report.at("gpu_p50_ms"), 1);
        EXPECT_NEAR(report.at("gpu_p95_ms").get<double>(), 35., 1e-12);
    }

    TEST(ShaderLabMetrics, RejectsIncompleteDuplicateAndInvalidTimingWindows)
    {
        constexpr std::array cpu{1., 1.};
        constexpr std::array partial{1.};
        const auto report = ShaderLabTiming(cpu, partial, 2);
        EXPECT_FALSE(report.at("complete").get<bool>());
        EXPECT_EQ(report.at("cpu_p50_ms"), 1);
        EXPECT_EQ(report.at("gpu_samples"), 1);
        EXPECT_TRUE(report.at("gpu_p50_ms").is_null());
        EXPECT_TRUE(report.at("gpu_p95_ms").is_null());
        EXPECT_FALSE(ShaderLabTiming(cpu, cpu, 1).at("complete").get<bool>());
        EXPECT_FALSE(ShaderLabTiming({}, {}, 0).at("complete").get<bool>());
        constexpr std::array invalid{-1., std::numeric_limits<double>::infinity()};
        const auto bad = ShaderLabTiming(invalid, cpu, 2);
        EXPECT_EQ(bad.at("cpu_valid_samples"), 0);
        EXPECT_EQ(bad.at("cpu_reason"), "invalid_duration");
        EXPECT_TRUE(bad.at("cpu_p95_ms").is_null());
    }

    nlohmann::json Comparison(bool control, std::array<double, 3> b_medians, bool quick = false)
    {
        constexpr std::array<uint8_t, 3> reference{255, 191, 255}, white{255, 255, 255};
        constexpr std::array depth{0.5f, 0.5f, 1.f};
        const auto identity = CompareShaderLabAo(reference, reference, depth, 3, 1);
        nlohmann::json report{{"candidate", control ? "production" : "ao.radius1"},
            {"policy", quick ? "quick" : "benchmark"}, {"build_configuration", "RelWithDebInfo"},
            {"identity", identity}, {"error", control ? identity : CompareShaderLabAo(reference, white, depth, 3, 1)}};
        const uint32_t samples = quick ? 8 : 120;
        std::array<std::vector<double>, 2> cpu, gpu;
        constexpr std::array order{0, 1, 1, 0, 0, 1};
        for (size_t i = 0; i < (quick ? 2 : order.size()); ++i)
        {
            const auto arm = order[i];
            const std::vector<double> records(samples, arm && !control ? 2. : 1.);
            const std::vector<double> draws(samples, arm ? b_medians[i / 2] : 10.);
            cpu[arm].insert(cpu[arm].end(), records.begin(), records.end());
            gpu[arm].insert(gpu[arm].end(), draws.begin(), draws.end());
            auto window = ShaderLabTiming(records, draws, samples);
            window["arm"] = arm ? "b" : "a";
            report["windows"].push_back(window);
        }
        for (const int arm : {0, 1})
            report[arm ? "b" : "a"] = ShaderLabTiming(cpu[arm], gpu[arm], samples * (quick ? 1 : 3));
        return report;
    }

    TEST(ShaderLabMetrics, QuickAndDebugRunsNeverCalibrateBenchmarkNoise)
    {
        auto quick = Comparison(true, {10., 10., 10.}, true);
        auto debug = Comparison(true, {10., 10., 10.});
        debug["build_configuration"] = "Debug";
        for (auto *report : {&quick, &debug})
        {
            FinalizeShaderLabComparison(*report);
            EXPECT_EQ(report->at("passed"), true);
            EXPECT_EQ(report->at("performance"), "diagnostic_only");
            EXPECT_TRUE(report->at("aa_max_delta_ms").is_null());
        }
    }

    TEST(ShaderLabMetrics, EveryPairedSavingMustExceedLargestControlSpread)
    {
        auto aa = Comparison(true, {10.5, 8., 10.5});
        FinalizeShaderLabComparison(aa);
        EXPECT_EQ(aa.at("gpu_paired_delta_ms"), nlohmann::json::array({0.5, -2., 0.5}));
        ASSERT_EQ(aa.at("aa_max_delta_ms"), 2.);
        auto ab = Comparison(false, {7., 8., 7.});
        FinalizeShaderLabComparison(ab, aa.at("aa_max_delta_ms").get<double>());
        EXPECT_EQ(ab.at("gpu_delta_percent"), -30);
        EXPECT_EQ(ab.at("performance"), "inconclusive");
        EXPECT_EQ(ab.at("verdict"), "inconclusive");
    }

    TEST(ShaderLabMetrics, CheaperGpuCannotWaiveLocalLossOrClaimAnImprovement)
    {
        auto ab = Comparison(false, {5., 6., 5.});
        FinalizeShaderLabComparison(ab, 2.);
        EXPECT_EQ(ab.at("gpu_delta_ms"), -5.);
        EXPECT_EQ(ab.at("cpu_delta_ms"), 1.);
        EXPECT_EQ(ab.at("cpu_p95_delta_ms"), 1.);
        EXPECT_EQ(ab.at("performance"), "all_pairs_beyond_aa_noise");
        EXPECT_EQ(ab.at("verdict"), "quality_tradeoff_requires_live_review");
        EXPECT_EQ(ab.at("quality_improvement"), "unverified");
        EXPECT_EQ(ab.at("motion"), "pending");
        EXPECT_EQ(ab.at("passed"), false);
        const auto &reasons = ab.at("reasons");
        EXPECT_NE(std::find(reasons.begin(), reasons.end(), "edge_error"), reasons.end());
        EXPECT_NE(std::find(reasons.begin(), reasons.end(), "local_detail_loss"), reasons.end());
    }

    TEST(ShaderLabMetrics, MissingControlOrIncompletePairsCannotProvideSpeedEvidence)
    {
        auto missing = Comparison(false, {5., 5., 5.});
        FinalizeShaderLabComparison(missing);
        EXPECT_EQ(missing.at("performance"), "inconclusive");
        auto partial = Comparison(true, {10., 10., 10.});
        partial["windows"][1]["complete"] = false;
        FinalizeShaderLabComparison(partial);
        EXPECT_TRUE(partial.at("aa_max_delta_ms").is_null());
        EXPECT_EQ(partial.at("passed"), false);
        auto wrong_order = Comparison(false, {5., 5., 5.});
        wrong_order["windows"][2]["arm"] = "a";
        FinalizeShaderLabComparison(wrong_order, 1.);
        EXPECT_EQ(wrong_order.at("performance"), "inconclusive");
    }
}
