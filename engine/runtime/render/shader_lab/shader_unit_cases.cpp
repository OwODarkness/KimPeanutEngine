#include "shader_unit_cases.h"

#include "asset/asset_product.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "data/texture_mipmap.h"
#include "render/frame_context.h"
#include "render/light/clustered_lighting.h"
#include "render/particle_source.h"
#include "render/passes/deferred_lighting_pass.h"
#include "render/passes/gi_compose_pass.h"
#include "render/prepared_render_asset_catalog.h"
#include "render/render_camera.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <nlohmann/json.hpp>

namespace kpengine::render
{
    namespace
    {
        using Json = nlohmann::json;
        using Texel = std::array<float, 4>;
        constexpr std::string_view lighting = "lighting.directional.normal_incidence";
        constexpr std::string_view gi = "gi.compose.confidence";
        constexpr std::string_view candle = "particles.candle";
        constexpr float sprite_step = 0.235f;
        struct CandleCase
        {
            const char *name;
            float age;
            bool flame;
            bool occluded;
        };
        constexpr std::array<CandleCase, 5> candles{{
            {"additive_sprites", 0.5f, false, false},
            {"warm_body", 0.42f, true, false},
            {"blue_rim", 0.055f, true, false},
            {"tapered_tip", 0.85f, true, false},
            {"occluded", 0.42f, true, true}
        }};
        constexpr std::array<float, 3> confidence{0.f, 0.5f, 1.f};

        struct DirectionalCase
        {
            const char *name;
            bool enabled;
            float direction_z;
            float intensity;
        };

        constexpr std::array<DirectionalCase, 4> lights{{
            {"disabled", false, -1.f, 1.f},
            {"reversed", true, 1.f, 1.f},
            {"unit", true, -1.f, 1.f},
            {"hdr", true, -1.f, 4.f}
        }};

        std::string StageHash(const data::ShaderData &shader)
        {
            const auto binary = asset::Sha256(std::as_bytes(std::span(shader.byte_code)));
            return asset::Sha256(shader.entry + ":" + binary.ToHex() + asset::Sha256(shader.source).ToHex()).ToHex();
        }

        graphics::TextureHandle ConstantPlane(graphics::RenderBackend &backend, const Texel &value,
                                              uint32_t width = 1, uint32_t height = 2)
        {
            std::array<uint16_t, 4> half{};
            std::transform(value.begin(), value.end(), half.begin(), data::FloatToHalf);
            data::TextureData texture;
            texture.format = TextureFormat::TEXTURE_FORMAT_RGBA16F;
            // The default two rows supply the prefiltered environment atlas bands.
            texture.width = width;
            texture.height = height;
            texture.pixels.resize(width * height * sizeof(half));
            for (size_t offset = 0; offset < texture.pixels.size(); offset += sizeof(half))
                std::memcpy(texture.pixels.data() + offset, half.data(), sizeof(half));
            graphics::TextureSettings settings;
            settings.format = texture.format;
            settings.usage = graphics::TextureUsage::TEXTURE_USAGE_TRANSFER_DST |
                             graphics::TextureUsage::TEXTURE_USAGE_SAMPLE;
            return backend.CreateTexture(texture, settings);
        }

        Texel ReadTexel(const uint8_t *bytes)
        {
            std::array<uint16_t, 4> half{};
            std::memcpy(half.data(), bytes, sizeof(half));
            Texel value{};
            std::transform(half.begin(), half.end(), value.begin(), data::HalfToFloat);
            return value;
        }

        void EvaluateCandle(Json &report, uint32_t step, std::span<const uint8_t> pixels)
        {
            constexpr uint32_t extent = ShaderUnitCases::kExtent;
            constexpr uint32_t mid = extent / 2;
            const auto read = [&](uint32_t x, uint32_t y) {
                return ReadTexel(pixels.data() + (y * extent + x) * 4 * sizeof(uint16_t));
            };
            const auto &test = candles[step];
            report["control"] = test.name;
            report["age"] = test.age;
            report["instances"] = test.flame ? 1 : 2;
            for (uint32_t y = 0; y < extent; ++y)
            {
                for (uint32_t x = 0; x < extent; ++x)
                {
                    const auto rgba = read(x, y);
                    const float u = (static_cast<float>(x) - mid) * sprite_step;
                    const float v = (static_cast<float>(y) - mid) * sprite_step;
                    const float coverage = std::max(0.f, 1.f - u * u - v * v);
                    const char *failure = nullptr;
                    if (!std::all_of(rgba.begin(), rgba.end(), [](float c) { return std::isfinite(c); }))
                        failure = "nonfinite";
                    else if (rgba[3] != 1.f)
                        failure = "alpha_mismatch";
                    else if (test.occluded || coverage == 0)
                    {
                        if (rgba[0] != 0 || rgba[1] != 0 || rgba[2] != 0)
                            failure = test.occluded ? "depth_leak" : "sprite_corner_leak";
                    }
                    else if (!test.flame)
                    {
                        // Two half-opacity white sprites add to one full radial profile.
                        for (size_t channel = 0; channel < 3; ++channel)
                            if (std::abs(rgba[channel] - coverage * coverage) > 0.002f)
                                failure = "additive_profile_mismatch";
                    }
                    if (failure)
                    {
                        report["reason"] = failure;
                        report["coordinate"] = {x, y};
                        report["actual"] = rgba;
                        return;
                    }
                }
            }
            const auto center = read(mid, mid);
            const std::array sides{read(mid - 1, mid), read(mid + 1, mid)};
            report["center"] = center;
            report["sides"] = sides;
            if (step == 1 && !(center[0] > 1.f && center[0] > center[1] && center[1] > center[2]))
                report["reason"] = "expected_warm_hdr_body";
            else if (step == 2 && !(center[2] > center[0] &&
                std::all_of(sides.begin(), sides.end(), [&](const Texel &side) {
                    return side[2] > center[2] && side[2] > side[0] && side[2] > side[1];
                })))
                report["reason"] = "expected_blue_rim_and_darker_core";
            else if (step == 3 && !(center[0] > 0.f && sides[0][0] < center[0] * 0.25f &&
                                    sides[1][0] < center[0] * 0.25f))
                report["reason"] = "expected_narrow_tip";
            else
                report["passed"] = true;
        }

        bool Reject(std::string &error, const char *reason)
        {
            error = reason;
            return false;
        }
    }

    uint32_t ShaderUnitCases::StepCount(std::string_view case_id) noexcept
    {
        if (case_id == lighting) return static_cast<uint32_t>(lights.size());
        if (case_id == gi) return static_cast<uint32_t>(confidence.size());
        if (case_id == candle) return static_cast<uint32_t>(candles.size());
        return 0;
    }

    nlohmann::json ShaderUnitCases::Describe()
    {
        auto cases = Json::array();
        for (const auto id : {lighting, gi})
        {
            const bool direct = id == lighting;
            cases.push_back({
                {"case_id", id}, {"input_revision", 1}, {"steps", StepCount(id)},
                {"program", direct ? "deferred_lighting.shader" : "gi_compose.shader"},
                {"variant", "bound"}, {"vertex", "gbuffer_debug_view.vert"},
                {"fragment", direct ? "deferred_lighting.frag" : "gi_compose.frag"},
                {"extent", {kExtent, kExtent}}, {"format", "rgba16f"},
                {"inputs", direct
                    ? Json{{"normal", {0, 0, 1}}, {"depth", 0.5}, {"roughness", 1},
                           {"albedo", {1, 1, 1}}, {"metallic", 0}, {"clustered", false},
                           {"light", {"disabled", "reversed", "unit", "hdr"}}}
                    : Json{{"beauty", 2}, {"fallback", 0.5}, {"irradiance", 0},
                           {"confidence", confidence}, {"beauty_alpha", 0.75}}}
            });
        }
        auto inputs = Json::array();
        for (const auto &test : candles)
            inputs.push_back({{"control", test.name}, {"age", test.age}, {"flame", test.flame},
                              {"instances", test.flame ? 1 : 2}, {"depth", test.occluded ? 0 : 1}});
        cases.push_back({
            {"case_id", candle}, {"input_revision", 1}, {"steps", StepCount(candle)},
            {"program", "particles.shader"}, {"variant", "bound"}, {"vertex", "particles.vert"},
            {"fragment", "particles.frag"}, {"requires_pipeline_dependency", "particles"},
            {"extent", {kExtent, kExtent}}, {"format", "rgba16f"},
            {"inputs", {{"sprite_step", sprite_step}, {"controls", inputs}}}
        });
        return cases;
    }

    bool ShaderUnitCases::Prepare(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets,
                                  std::string_view case_id, std::string &error)
    {
        if (!StepCount(case_id)) return Reject(error, "unknown_shader_unit_case");
        std::shared_ptr<const asset::ShaderProgramResource> program;
        if (case_id == candle)
        {
            const auto pipeline = assets.GetPipeline(assets.GetSelectedPipeline());
            if (pipeline) program = assets.GetPipelineProgram(*pipeline, "particles");
            if (!program) return Reject(error, "particles.candle requires the particles shader dependency. Launch the particles profile.");
        }
        else
        {
            const auto role = case_id == lighting ? BuiltInRenderAsset::DeferredLightingProgram : BuiltInRenderAsset::GiComposeProgram;
            program = assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(role));
        }
        if (!program) return Reject(error, "missing_shader_unit_program");
        const auto vertex = assets.Get<asset::ShaderResource>(program->GetData(
            ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL));
        const auto fragment = assets.Get<asset::ShaderResource>(program->GetData(
            ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL));
        if (!vertex || !vertex->data || vertex->status != asset::ShaderStatus::Ready ||
            !fragment || !fragment->data || fragment->status != asset::ShaderStatus::Ready)
            return Reject(error, "missing_shader_unit_stage");
        return Prepare(backend, *vertex->data, *fragment->data, case_id, error);
    }

    bool ShaderUnitCases::Prepare(graphics::RenderBackend &backend, data::ShaderData &vertex, data::ShaderData &fragment,
                                  std::string_view case_id, std::string &error)
    {
        error.clear();
        if (!StepCount(case_id)) return Reject(error, "unknown_shader_unit_case");
        if (!case_id_.empty()) return Reject(error, "shader_unit_already_prepared");
        if (vertex.stage != ShaderStage::SHADER_STAGE_VERTEX || fragment.stage != ShaderStage::SHADER_STAGE_FRAGMENT ||
            vertex.api != backend.GetGraphicsAPI() || fragment.api != vertex.api)
            return Reject(error, "shader_unit_stage_mismatch");

        shader_hash_ = asset::Sha256(StageHash(vertex) + StageHash(fragment)).ToHex();
        if (case_id == candle)
        {
            case_id_ = candle;
            if (particles_.PrepareResources(backend, vertex, fragment) && fullscreen_.Initialize(backend) &&
                CreateInputs(backend)) return true;
            Cleanup(backend);
            return Reject(error, "particle_unit_resource_creation_failed");
        }
        case_id_ = case_id == lighting ? lighting : gi;
        const auto desc = case_id_ == lighting ? DeferredLightingPass::DescribePipeline(vertex, fragment)
                                               : GiComposePass::DescribePipeline(vertex, fragment);
        pipeline_ = backend.CreatePipelineResource(desc);
        if (!pipeline_.IsValid() || !fullscreen_.Initialize(backend) || !CreateInputs(backend))
        {
            Cleanup(backend);
            return Reject(error, "shader_unit_resource_creation_failed");
        }
        return true;
    }

    bool ShaderUnitCases::CreateInputs(graphics::RenderBackend &backend)
    {
        if (case_id_ == candle)
        {
            // The production fragment fetches depth by integer framebuffer coordinates.
            textures_[0] = ConstantPlane(backend, {1, 0, 0, 0}, kExtent, kExtent);
            textures_[1] = ConstantPlane(backend, {0, 0, 0, 0}, kExtent, kExtent);
            return textures_[0].IsValid() && textures_[1].IsValid();
        }
        constexpr std::array<Texel, 6> direct_inputs{{
            {1, 1, 1, 1}, {0, 0, 1, 0}, {0, 1, 1, 1}, {0.5f, 0, 0, 0}, {0, 0, 0, 0}, {1, 0, 0, 0}
        }};
        constexpr std::array<Texel, 6> gi_inputs{{
            {2, 2, 2, 0.75f}, {0.5f, 0.5f, 0.5f, 1}, {1, 1, 1, 1},
            {0, 0, 0, confidence[0]}, {0, 0, 0, confidence[1]}, {0, 0, 0, confidence[2]}
        }};
        const auto &inputs = case_id_ == lighting ? direct_inputs : gi_inputs;
        for (size_t i = 0; i < inputs.size(); ++i)
        {
            textures_[i] = ConstantPlane(backend, inputs[i]);
            if (!textures_[i].IsValid()) return false;
        }
        return true;
    }

    bool ShaderUnitCases::BindLighting(FrameContext &frame, std::span<const std::byte> payload, uint32_t phase,
                                       graphics::ResourceBindingSetDesc &bindings) const
    {
        const auto storage = frame.UploadReadOnlyStorage(payload, 4);
        if (!storage.buffer.IsValid()) return false;

        DeferredLightingGpuData camera{};
        camera.inverse_view_projection = Matrix4f::Identity();
        camera.camera_world_position = {0, 0, 1, 1};
        camera.directional_shadow_params.w_ = static_cast<float>(phase);
        // Disabling IBL adds a constant ambient term. Sample black IBL instead.
        camera.environment_ibl_params = {1, 2, 1, 0};
        const auto constants = frame.AllocateUniform(camera);
        const auto shadows = frame.AllocateUniform(PointShadowGpuData{});
        if (!constants.IsValid() || !shadows.IsValid()) return false;

        const auto &[albedo, normal, material, depth, black, unoccluded] = textures_;
        const auto sample = [this](uint32_t binding, graphics::TextureHandle image) {
            return graphics::SampledTextureBinding{0, binding, image, fullscreen_.LinearSampler()};
        };
        bindings.bindings = {
            sample(0, albedo), sample(1, normal), sample(2, material), sample(3, depth), storage,
            graphics::UniformBufferBinding{0, 5, constants.buffer, constants.offset, constants.range},
            sample(6, unoccluded), sample(7, black), sample(8, black), sample(9, black), sample(10, black),
            sample(11, unoccluded), sample(12, unoccluded),
            graphics::UniformBufferBinding{0, 13, shadows.buffer, shadows.offset, shadows.range},
            sample(15, unoccluded), sample(16, black)
        };
        return true;
    }

    bool ShaderUnitCases::BindGi(FrameContext &frame, uint32_t step,
                                 graphics::ResourceBindingSetDesc &bindings) const
    {
        // Normal composition mode, with both the constant writer and bypass disabled.
        const auto constants = frame.AllocateUniform(GiComposeConstants{});
        if (!constants.IsValid()) return false;
        const auto sampler = fullscreen_.LinearSampler();
        const auto beauty = textures_[0], fallback = textures_[1], albedo = textures_[2];
        const auto irradiance = textures_[3 + step], nonmetal = textures_[3];
        bindings.bindings = {
            graphics::SampledTextureBinding{0, 0, beauty, sampler},
            graphics::SampledTextureBinding{0, 1, fallback, sampler},
            graphics::SampledTextureBinding{0, 2, irradiance, sampler},
            graphics::SampledTextureBinding{0, 3, albedo, sampler},
            graphics::SampledTextureBinding{0, 4, nonmetal, sampler},
            graphics::UniformBufferBinding{0, 5, constants.buffer, constants.offset, constants.range}
        };
        return true;
    }

    bool ShaderUnitCases::Record(FrameContext &frame, graphics::CommandRecorder &recorder, uint32_t step,
                                 std::string &error)
    {
        error.clear();
        if (!frame.IsActive() || step >= StepCount(case_id_)) return Reject(error, "invalid_shader_unit_step");
        if (case_id_ == candle)
        {
            const auto &test = candles[step];
            RenderCamera camera;
            camera.SetProjectionMode(CameraProjectionMode::Orthographic);
            camera.SetAspect(1.f);
            camera.SetOrthographicHeight(kExtent * sprite_step);
            auto packet = std::make_shared<ParticlePacket>();
            packet->world_bounds = {{-1.f, -1.f, 0.f}, {1.f, 1.f, 0.f}};
            packet->candle_flame = test.flame;
            packet->samples.assign(test.flame ? 1u : 2u, ParticleSample{{}, 1.f, {1.f, 1.f, 1.f}, 1.f - test.age});
            const std::array<std::shared_ptr<const ParticlePacket>, 1> packets{packet};
            const auto result = particles_.Record(frame, camera, {}, packets, textures_[test.occluded ? 1 : 0],
                                                  fullscreen_, recorder);
            if (!result.succeeded || result.instances != packet->samples.size() || result.draw_calls != 1)
                return Reject(error, "particle_unit_draw_failed");
            return true;
        }
        graphics::ResourceBindingSetDesc desc{};
        if (case_id_ == lighting)
        {
            const auto &test = lights[step];
            LightGpuData light{};
            light.enabled = test.enabled ? 1u : 0u;
            light.color_intensity = {1, 1, 1, test.intensity};
            light.direction_inner_cone = {0, 0, test.direction_z, 0};
            ClusterLightingData unclustered;
            unclustered.header.identity[1] = 1;
            if (!BindLighting(frame, unclustered.Pack(std::span(&light, 1)), 0, desc))
                return Reject(error, "shader_unit_upload_failed");
        }
        else if (!BindGi(frame, step, desc))
            return Reject(error, "shader_unit_upload_failed");
        return Draw(frame, recorder, desc, error);
    }

    bool ShaderUnitCases::RecordClustered(FrameContext &frame, graphics::CommandRecorder &recorder,
                                          const ClusteredLighting &clusters, uint32_t phase, std::string &error)
    {
        error.clear();
        if (!frame.IsActive() || case_id_ != lighting || clusters.Payload().empty())
            return Reject(error, "invalid_shader_unit_lighting");
        graphics::ResourceBindingSetDesc desc{};
        if (!BindLighting(frame, clusters.Payload(), phase, desc))
            return Reject(error, "shader_unit_upload_failed");
        return Draw(frame, recorder, desc, error);
    }

    bool ShaderUnitCases::Draw(FrameContext &frame, graphics::CommandRecorder &recorder,
                               const graphics::ResourceBindingSetDesc &desc, std::string &error)
    {
        const auto bindings = frame.AllocateResourceBindingSet(pipeline_, desc);
        if (!bindings.IsValid() || !recorder.BindPipeline(pipeline_))
            return Reject(error, "shader_unit_pipeline_binding_failed");
        recorder.BindMesh(fullscreen_.Mesh());
        if (!recorder.BindResourceBindings(pipeline_, bindings))
            return Reject(error, "shader_unit_descriptor_binding_failed");
        recorder.DrawIndexed();
        if (recorder.HasRecordingFailure()) return Reject(error, "shader_unit_draw_failed");
        return true;
    }

    nlohmann::json ShaderUnitCases::Evaluate(uint32_t step, std::span<const uint8_t> rgba16f) const
    {
        Json result{{"case_id", case_id_}, {"input_revision", 1}, {"step", step},
                    {"shader_hash", shader_hash_}, {"passed", false}};
        constexpr uint32_t pixel_bytes = 4 * sizeof(uint16_t);
        if (step >= StepCount(case_id_) || rgba16f.size() != kExtent * kExtent * pixel_bytes)
        {
            result["reason"] = "invalid_step_or_rgba16f_extent";
            return result;
        }

        if (case_id_ == candle)
        {
            EvaluateCandle(result, step, rgba16f);
            return result;
        }
        float expected = 0;
        float tolerance = 0;
        const bool direct = case_id_ == lighting;
        if (direct)
        {
            const auto &test = lights[step];
            result["control"] = test.name;
            if (test.enabled && test.direction_z < 0)
            {
                // At normal incidence, diffuse = 0.96/pi and specular = 0.04/(4*pi).
                expected = test.intensity * 0.97f / std::numbers::pi_v<float>;
                tolerance = expected / 1024.f;
            }
        }
        else
        {
            result["confidence"] = confidence[step];
            expected = 2.f - confidence[step] * 0.5f;
        }

        constexpr uint32_t center = kExtent * kExtent / 2;
        result["expected"] = Texel{expected, expected, expected, direct ? 1.f : 0.75f};
        result["actual"] = ReadTexel(rgba16f.data() + center * pixel_bytes);
        result["rgb_absolute_tolerance"] = tolerance;
        result["coordinate"] = {kExtent / 2, kExtent / 2};
        // The camera faces the light exactly only at the center. Other pixels still require coverage.
        const bool center_only = direct && expected > 0;
        result["rgb_pixels_checked"] = center_only ? 1u : kExtent * kExtent;
        for (uint32_t pixel = 0; pixel < kExtent * kExtent; ++pixel)
        {
            const auto value = ReadTexel(rgba16f.data() + pixel * pixel_bytes);
            const bool finite = std::all_of(value.begin(), value.end(), [](float x) { return std::isfinite(x); });
            const bool check_rgb = !center_only || pixel == center;
            const bool mismatch = check_rgb && std::any_of(value.begin(), value.begin() + 3, [&](float x) {
                return std::abs(x - expected) > tolerance;
            });
            if (!finite || mismatch || value[3] != (direct ? 1.f : 0.75f))
            {
                result["reason"] = !finite ? "nonfinite" : mismatch ? "rgb_mismatch" : "alpha_mismatch";
                result["coordinate"] = {pixel % kExtent, pixel / kExtent};
                result["actual"] = value;
                return result;
            }
        }
        result["passed"] = true;
        return result;
    }

    void ShaderUnitCases::Cleanup(graphics::RenderBackend &backend)
    {
        particles_.Cleanup(backend);
        for (auto &texture : textures_)
        {
            if (texture.IsValid()) backend.DestroyTexture(texture);
            texture = {};
        }
        fullscreen_.Cleanup(backend);
        if (pipeline_.IsValid()) backend.DestroyPipelineResource(pipeline_);
        pipeline_ = {};
        case_id_ = {};
        shader_hash_.clear();
    }
}
