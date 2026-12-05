#include <gtest/gtest.h>
#include <limits>
#include "render/gi/gi_inputs.h"
#include "render/renderer_frame_targets.h"
#include "render/render_pass_declaration.h"
#include "render/render_graph/pipeline_compiler.h"

using namespace kpengine;
using namespace kpengine::render;

TEST(GiInputsTest, ZeroConfidencePreservesBeautyAndEmission)
{
    const Vector3f beauty{3, 2, 1};
    const auto result = ComposeGiIrradiance(beauty, {1, 1, 1}, {0.5f, 0.5f, 0.5f}, 0, {100, 100, 100}, 0);
    EXPECT_EQ(result.x_, beauty.x_); EXPECT_EQ(result.y_, beauty.y_); EXPECT_EQ(result.z_, beauty.z_);
    EXPECT_EQ(ComposeGiIrradiance(beauty, {}, {}, 0, {}, std::numeric_limits<float>::quiet_NaN()).x_, 3);
}

TEST(GiInputsTest, IrradianceReplacesFallbackAndAppliesReceiverAlbedoOnce)
{
    constexpr float pi = 3.14159265358979323846f;
    const auto result = ComposeGiIrradiance({3, 3, 3}, {1, 1, 1}, {0.5f, 0.25f, 0.f}, 0, {pi, pi, pi}, 1);
    EXPECT_NEAR(result.x_, 2.48f, 1e-6f);
    EXPECT_NEAR(result.y_, 2.24f, 1e-6f);
    EXPECT_NEAR(result.z_, 2.f, 1e-6f);
}

TEST(GiInputsTest, MetallicReceiverHasNoDiffuseGiAndPartialCoverageIsLinear)
{
    const auto metal = ComposeGiIrradiance({3, 3, 3}, {}, {0.8f, 0.7f, 0.6f}, 1, {100, 100, 100}, 1);
    EXPECT_EQ(metal.x_, 3); EXPECT_EQ(metal.y_, 3); EXPECT_EQ(metal.z_, 3);
    const auto half = ComposeGiIrradiance({3, 3, 3}, {1, 1, 1}, {}, 0, {}, 0.5f);
    EXPECT_EQ(half.x_, 2.5f);
}

TEST(GiInputsTest, UnimplementedEstimatorsRemainExplicitlyOff)
{
    for (auto mode : {RealtimeGiMode::Off, RealtimeGiMode::Ssgi, RealtimeGiMode::ScreenProbes, RealtimeGiMode::WorldIrradiance})
        EXPECT_EQ(ResolveGiMode(GiInputSettings{mode}), RealtimeGiMode::Off);
}

TEST(GiInputsTest, EmissiveAttachmentAndGiPortsHaveExactLayoutsAndPermissions)
{
    const auto gbuffer = RendererFrameTargets::BuildDesc(RenderTargetName::GBuffer, 13, 7);
    ASSERT_EQ(gbuffer.color_attachments.size(), 7U);
    EXPECT_EQ(gbuffer.color_attachments[6].format, TextureFormat::TEXTURE_FORMAT_RGBA16F);
    const auto catalog = CreateRenderFramePassCatalog();
    const auto lighting = catalog.Find("render.gi_lighting");
    ASSERT_NE(lighting, nullptr);
    ASSERT_TRUE(lighting->outputs.at("hdr").layout);
    EXPECT_EQ(lighting->outputs.at("hdr").layout->color_attachments.size(), 3U);
    ASSERT_TRUE(lighting->inputs.contains("tlas"));
    EXPECT_TRUE(lighting->inputs.at("tlas").optional);
    EXPECT_EQ(lighting->inputs.at("tlas").usage, RenderGraphUsage::AccelerationStructureRead);
    const auto compose = catalog.Find("render.gi_compose");
    ASSERT_NE(compose, nullptr);
    EXPECT_EQ(compose->inputs.at("lighting").frame_role, RenderFrameResourceRole::GiLighting);
    EXPECT_EQ(compose->outputs.at("hdr").frame_role, RenderFrameResourceRole::SceneHdr);
}
