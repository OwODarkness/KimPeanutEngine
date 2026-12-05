#include <gtest/gtest.h>
#include <limits>
#include <nlohmann/json.hpp>
#include "render/gi/hierarchical_depth.h"
#include "render/render_camera.h"
#include "render/render_pass_declaration.h"
#include "render/render_graph/pipeline_compiler.h"
#include "resource/pipeline_processor.h"
#include "data/texture_mipmap.h"

using namespace kpengine;
using namespace kpengine::render;

TEST(HierarchicalDepthTest, BoundedCeilLevelsAndExactPayload)
{
    EXPECT_EQ(HierarchicalDepth::LevelCount(1, 1), 1u);
    EXPECT_EQ(HierarchicalDepth::LevelCount(4096, 4096), 13u);
    EXPECT_EQ(HierarchicalDepth::LevelCount(0, 1), 0u);
    EXPECT_EQ(HierarchicalDepth::LevelCount(4097, 1), 0u);
    EXPECT_EQ(HierarchicalDepth::PayloadBytes(3, 5), (15u + 6u + 2u + 1u) * 8u);
    EXPECT_EQ(data::GetTextureMipByteCount(3, 5, TextureFormat::TEXTURE_FORMAT_RG32F), 120u);
    graphics::GraphicsCapabilities capabilities;
    EXPECT_FALSE(capabilities.SupportsTextureFormat(TextureFormat::TEXTURE_FORMAT_RG32F));
    capabilities.rg32f_render_targets = true;
    EXPECT_TRUE(capabilities.SupportsTextureFormat(TextureFormat::TEXTURE_FORMAT_RG32F));
}

TEST(HierarchicalDepthTest, ConservativeAgainstIndependentFootprintOracle)
{
    for (const auto extent : {std::pair{1u, 1u}, {1u, 19u}, {19u, 1u}, {13u, 7u}, {32u, 17u}})
    {
        const auto [width, height] = extent;
        std::vector<DepthInterval> level(width * height);
        for (uint32_t i = 0; i < level.size(); ++i)
            if (i % 5) level[i] = HierarchicalDepth::Surface(0.01f + float((i * 37) % 101));
        const auto original = level;
        uint32_t current_width = width, current_height = height;
        for (uint32_t mip = 0; mip < HierarchicalDepth::LevelCount(width, height); ++mip)
        {
            const uint32_t footprint = 1u << mip;
            for (uint32_t y = 0; y < current_height; ++y) for (uint32_t x = 0; x < current_width; ++x)
            {
                float minimum = std::numeric_limits<float>::infinity(), maximum = 0.f;
                for (uint32_t sy = y * footprint; sy < std::min(height, (y + 1) * footprint); ++sy)
                    for (uint32_t sx = x * footprint; sx < std::min(width, (x + 1) * footprint); ++sx)
                    {
                        const auto value = original[sy * width + sx];
                        if (!value.Valid()) continue;
                        minimum = std::min(minimum, value.minimum); maximum = std::max(maximum, value.maximum);
                    }
                const auto actual = level[y * current_width + x];
                EXPECT_EQ(actual.Valid(), maximum > 0.f);
                if (actual.Valid()) { EXPECT_FLOAT_EQ(actual.minimum, minimum); EXPECT_FLOAT_EQ(actual.maximum, maximum); }
            }
            if (current_width == 1 && current_height == 1) break;
            level = HierarchicalDepth::Reduce(level, current_width, current_height);
            current_width = (current_width + 1) / 2; current_height = (current_height + 1) / 2;
        }
    }
}

TEST(HierarchicalDepthTest, EmptyNanAndThinEdgeNeverBecomeFakeWalls)
{
    for (float depth : {0.f, -1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
        EXPECT_FALSE(HierarchicalDepth::Surface(depth).Valid());
    std::vector<DepthInterval> source(15);
    const auto empty = HierarchicalDepth::Reduce(source, 5, 3);
    for (const auto value : empty) EXPECT_FALSE(value.Valid());
    source.back() = HierarchicalDepth::Surface(500.f);
    auto output = HierarchicalDepth::Reduce(source, 5, 3);
    ASSERT_EQ(output.size(), 6u);
    EXPECT_TRUE(output.back().Valid());
    EXPECT_LE(output.back().minimum, 500.f); EXPECT_GE(output.back().maximum, 500.f);
    EXPECT_TRUE(HierarchicalDepth::Reduce({}, 5, 3).empty());
}

TEST(HierarchicalDepthTest, PerspectiveAndOrthographicDepthRoundTrip)
{
    for (auto mode : {CameraProjectionMode::Perspective, CameraProjectionMode::Orthographic})
    {
        RenderCamera camera; camera.SetProjectionMode(mode);
        const auto projection = camera.GetCameraData().proj.Transpose();
        const auto inverse = projection.Inverse();
        for (float depth : {0.11f, 1.f, 7.f, 99.f})
        {
            const auto clip = projection * Vector4f{0, 0, -depth, 1};
            const float hardware_depth = (clip.z_ / clip.w_ + 1.f) * 0.5f;
            const auto reconstructed = inverse * Vector4f{0, 0, hardware_depth * 2 - 1, 1};
            EXPECT_NEAR(-reconstructed.z_ / reconstructed.w_, depth, depth * 0.001f);
        }
    }
}

TEST(HierarchicalDepthTest, CompilerPreservesShiftOrderingAndCapabilityRejection)
{
    using Json = nlohmann::json;
    const auto source = Json::parse(R"({"schema_version":1,"id":"hiz_fixture",
      "imports":{"gbuffer":{"kind":"texture","provider":"frame.gbuffer"}},
      "resources":{"a":{"kind":"texture","format":"rg32f","extent":"frame"},
                   "b":{"kind":"texture","format":"rg32f","extent":"frame","extent_shift":1}},
      "passes":[{"id":"base","type":"render.hiz_initialize","type_version":1,"inputs":{"source":"$imports.gbuffer"},"outputs":{"interval":{"resource":"$resources.a","load":"clear"}}},
                {"id":"reduce","type":"render.hiz_reduce","type_version":1,"inputs":{"source":"base.interval"},"outputs":{"interval":{"resource":"$resources.b","load":"clear"}}}],
      "exports":{"depth":"reduce.interval"}})");
    auto parsed = data::ParsePipelineDocument(source.dump(), "hiz_fixture.renderpipeline"); ASSERT_TRUE(parsed);
    auto artifact = resource::PreparePipelineArtifact(parsed.document); ASSERT_TRUE(artifact);
    auto environment = CreateRenderFrameEnvironment({}); environment.width = 13; environment.height = 7;
    auto result = CompilePipelineArtifact(artifact.artifact, CreateRenderFramePassCatalog(), environment); ASSERT_TRUE(result);
    const auto &graph = *result.pipeline->compilation.graph;
    ASSERT_EQ(graph.Passes().size(), 2u); EXPECT_EQ(graph.Passes()[0].name, "base");
    bool found = false;
    for (const auto &entry : graph.Resources()) if (entry.name == "$resources.b")
    { found = true; EXPECT_TRUE(entry.frame_extent); EXPECT_EQ(entry.frame_extent_shift, 1u); }
    EXPECT_TRUE(found);
    const auto &gbuffer = *environment.providers.at("frame.gbuffer").texture;
    uint64_t pixel_bytes = 4;
    for (const auto &attachment : gbuffer.color_attachments)
        pixel_bytes += data::GetTextureMipByteCount(1, 1, attachment.format);
    environment.max_texture_bytes = pixel_bytes * 13u * 7u + (13u * 7u + 7u * 4u) * 8u;
    EXPECT_TRUE(CompilePipelineArtifact(artifact.artifact, CreateRenderFramePassCatalog(), environment));
    --environment.max_texture_bytes;
    EXPECT_FALSE(CompilePipelineArtifact(artifact.artifact, CreateRenderFramePassCatalog(), environment));
    environment.max_texture_bytes = 512ULL * 1024 * 1024;
    environment.capabilities["hiz_rg32f"] = false;
    EXPECT_FALSE(CompilePipelineArtifact(artifact.artifact, CreateRenderFramePassCatalog(), environment));
    for (const auto shift : {Json(-1), Json(13), Json(0.5)})
    {
        auto invalid = source; invalid["resources"]["b"]["extent_shift"] = shift;
        EXPECT_FALSE(data::ParsePipelineDocument(invalid.dump(), "bad.renderpipeline"));
    }
}
