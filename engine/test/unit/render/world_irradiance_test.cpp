#include <gtest/gtest.h>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include "render/gi/world_irradiance_cache.h"
#include "render/gi/gi_inputs.h"
#include "render/passes/world_irradiance_pass.h"
#include "render/render_graph/pipeline_composition.h"
#include "render/render_graph/pipeline_compiler.h"
#include "../../support/production_pipeline_fixture.h"
#include "../../support/fake_render_backend.h"

using namespace kpengine;
using namespace kpengine::render;

TEST(WorldIrradianceTest, LayoutFitsTheCombinedLogicalBudgetAndNeverCrossesTiles)
{
    EXPECT_EQ(WorldIrradianceCache::Count,12288);
    EXPECT_EQ(WorldIrradianceCache::AtlasBytes,60u*1024*1024);
    EXPECT_EQ(WorldIrradianceCache::ScratchBytes,512u*1024);
    const auto irradiance=WorldIrradiancePass::DescribeTarget(WorldGiTarget::IrradianceRead);
    const auto distance=WorldIrradiancePass::DescribeTarget(WorldGiTarget::DistanceRead);
    EXPECT_EQ(irradiance.width,1024);EXPECT_EQ(irradiance.height,768);
    EXPECT_EQ(distance.width,2048);EXPECT_EQ(distance.height,1536);
    EXPECT_EQ(distance.color_attachments[0].format,TextureFormat::TEXTURE_FORMAT_RG32F);
    const auto query=WorldIrradiancePass::DescribeTarget(WorldGiTarget::Query,127,71);
    EXPECT_EQ(query.width,64);EXPECT_EQ(query.height,36);
    EXPECT_EQ(WorldIrradianceCache::Coordinates(0),(std::array<uint32_t,3>{0,0,0}));
    EXPECT_EQ(WorldIrradianceCache::Coordinates(12287),(std::array<uint32_t,3>{31,11,31}));
    for(uint32_t tile:{8u,16u})for(uint32_t y=0;y<tile;++y)for(uint32_t x=0;x<tile;++x)
    {
        const auto source=WorldIrradianceCache::BorderSource(x,y,tile);
        EXPECT_GE(source[0],1);EXPECT_LE(source[0],tile-2);
        EXPECT_GE(source[1],1);EXPECT_LE(source[1],tile-2);
    }
}
TEST(WorldIrradianceTest, OnlyAcceptedCompleteUpdatesPublishBanksAgesAndCursor)
{
    WorldIrradianceCache cache;const GiSceneRevision revision{1,1,1,1,1};
    cache.BeginFrame(revision,{});const auto read=cache.ReadIndex();
    cache.Commit(true);EXPECT_EQ(cache.Initialized(),0);EXPECT_EQ(cache.ReadIndex(),read);
    cache.Recorded();cache.Commit(false);EXPECT_EQ(cache.Frame(),1);EXPECT_EQ(cache.Start(),0);
    cache.BeginFrame(revision,{});cache.Recorded();cache.Commit(true);
    EXPECT_EQ(cache.ReadIndex(),1-read);EXPECT_EQ(cache.Frame(),2);EXPECT_EQ(cache.Initialized(),512);
    EXPECT_EQ(cache.Start(),512);EXPECT_EQ(cache.Records()[0].updated,1);
    for(unsigned i=1;i<24;++i){cache.BeginFrame(revision,{});cache.Recorded();cache.Commit(true);}
    EXPECT_EQ(cache.Initialized(),WorldIrradianceCache::Count);EXPECT_EQ(cache.Start(),0);
    for(const auto &record:cache.Records())EXPECT_GT(record.updated,0);
}
TEST(WorldIrradianceTest, DirtyGeometryAndRadiometryLoseConfidenceBeforeAnyAcceptedUpdate)
{
    WorldIrradianceCache cache;GiSceneRevision revision{1,1,1,1,1};
    cache.BeginFrame(revision,{});cache.Recorded();cache.Commit(true);
    const auto resets=cache.Resets();
    cache.BeginFrame(revision,{});EXPECT_EQ(cache.Initialized(),512);EXPECT_EQ(cache.Resets(),resets);
    ++revision.geometry;cache.BeginFrame(revision,{});EXPECT_EQ(cache.Initialized(),0);
    for(const auto &record:cache.Records())EXPECT_EQ(record.updated,0);
    cache.Recorded();cache.Commit(false);EXPECT_EQ(cache.Initialized(),0);
    cache.BeginFrame(revision,{});cache.Recorded();cache.Commit(true);
    ++revision.lights;cache.BeginFrame(revision,{});EXPECT_EQ(cache.Initialized(),0);
    cache.Recorded();cache.Commit(true);++revision.environment;
    cache.BeginFrame(revision,{});EXPECT_EQ(cache.Initialized(),0);
}
TEST(WorldIrradianceTest, VolumeChangeAndFreezeHaveExplicitIndependentState)
{
    WorldIrradianceCache a,b;WorldIrradianceSettings s;
    a.BeginFrame({1,1,1,1,1},s);a.Recorded();a.Commit(true);
    s.freeze=true;a.BeginFrame({1,1,1,1,1},s);EXPECT_EQ(a.Updates(),0);EXPECT_EQ(a.Initialized(),512);
    a.Recorded();a.Commit(true);EXPECT_EQ(a.Start(),512);EXPECT_EQ(b.Initialized(),0);
    s.origin.x_+=1;a.BeginFrame({1,1,1,1,1},s);EXPECT_EQ(a.Initialized(),0);
    s.updates=513;EXPECT_FALSE(s.Valid());EXPECT_THROW(a.BeginFrame({},s),std::invalid_argument);
    s.updates=512;s.rays=129;EXPECT_FALSE(s.Valid());
    s.rays=128;s.origin.y_=std::numeric_limits<float>::quiet_NaN();EXPECT_FALSE(s.Valid());
}
TEST(WorldIrradianceTest, ContinuousDirtyEpochsDoNotStarveTheEndOfTheVolume)
{
    WorldIrradianceCache cache;std::vector<bool> visited(WorldIrradianceCache::Count);
    for(uint32_t epoch=1;epoch<=24;++epoch)
    {
        cache.BeginFrame({1,1,1,1,epoch},{});
        for(uint32_t i=0;i<WorldIrradianceCache::Count;++i)
            if(cache.Records()[i].slot!=UINT32_MAX)visited[i]=true;
        cache.Recorded();cache.Commit(true);
    }
    EXPECT_EQ(cache.Start(),0);EXPECT_EQ(cache.Frame(),25);
    for(bool sampled:visited)EXPECT_TRUE(sampled);
}
TEST(WorldIrradianceTest, PositiveDistanceMomentsRejectOccludedReceivers)
{
    EXPECT_FLOAT_EQ(WorldIrradianceCache::Visibility(.5f,1,1),1);
    EXPECT_FLOAT_EQ(WorldIrradianceCache::Visibility(2,1,1),0);
    EXPECT_FLOAT_EQ(WorldIrradianceCache::Visibility(2,1,.9f),0);
    EXPECT_GT(WorldIrradianceCache::Visibility(2,1,2),0);
    EXPECT_LT(WorldIrradianceCache::Visibility(3,1,2),WorldIrradianceCache::Visibility(2,1,2));
}
TEST(WorldIrradianceTest, ConstantIncomingRadianceHasPiIntegralForEveryNormalAndPhase)
{
    for(uint32_t phase:{1u,2u,17u,1023u})for(auto n:{Vector3f{0,0,1},Vector3f{1,0,0},Vector3f{.3f,.4f,.8660254f}})
    {
        double weights=0,sum=0;
        for(uint32_t ray=0;ray<128;++ray)
        {
            const double z=1-2*(ray+.5)/128;
            const double angle=2*std::numbers::pi*std::fmod(ray*.61803398875+(phase%1024)*.41421356237,1.);
            const double w=std::max(0.,std::sqrt(1-z*z)*(std::cos(angle)*n.x_+std::sin(angle)*n.y_)+z*n.z_);
            sum+=7*w;weights+=w;
        }
        EXPECT_NEAR(sum*std::numbers::pi/weights,7*std::numbers::pi,1e-10);
    }
}
TEST(WorldIrradianceTest, TargetsHaveIndependentOwnersAndResizePreservesWorldField)
{
    auto probe=std::make_shared<test::BackendProbe>();test::FakeBackend backend(probe);
    WorldIrradiancePass a,b;ASSERT_TRUE(a.EnsureTargets(backend,127,71));ASSERT_TRUE(b.EnsureTargets(backend,127,71));
    const auto before=a.Target(WorldGiTarget::IrradianceRead)->GetHandle();
    EXPECT_NE(before,b.Target(WorldGiTarget::IrradianceRead)->GetHandle());
    ASSERT_TRUE(a.EnsureTargets(backend,65,33));EXPECT_EQ(a.Target(WorldGiTarget::IrradianceRead)->GetHandle(),before);
    EXPECT_EQ(a.Target(WorldGiTarget::Query)->GetWidth(),33);
    a.Cleanup(backend);b.Cleanup(backend);EXPECT_EQ(a.Target(WorldGiTarget::IrradianceRead),nullptr);
    EXPECT_EQ(probe->render_target_destroy_count,static_cast<int>(probe->targets.size()));
}
TEST(WorldIrradianceTest, WorldRequestReportsItsSupportedScreenFallback)
{
    GiInputSettings s;s.requested=RealtimeGiMode::WorldIrradiance;
    EXPECT_EQ(ResolveGiMode(s,true,true,true),RealtimeGiMode::WorldIrradiance);
    EXPECT_EQ(ResolveGiMode(s,true,true,false),RealtimeGiMode::ScreenProbes);
    EXPECT_EQ(ResolveGiMode(s),RealtimeGiMode::Off);
}
TEST(WorldIrradianceTest, ProductionGraphSchedulesWorldUpdatesWithPathTracingDisabled)
{
    const auto catalog=CreateRenderFramePassCatalog();
    const auto composed=ComposePipelineArtifact(test::LoadPipelineRoot("pipeline/gi5.renderpipeline"),catalog);
    ASSERT_TRUE(composed)<<(composed.diagnostics.empty()?"":composed.diagnostics.front().message);
    auto env=CreateRenderFrameEnvironment({});env.width=127;env.height=71;
    const auto plan=CompileRenderFramePlan(composed.artifact,catalog,env);
    ASSERT_TRUE(plan.Succeeded())<<(plan.compilation.diagnostics.empty()?"":plan.compilation.diagnostics.front().message);
    unsigned world=0;
    for(const auto &pass:plan.compilation.graph->Passes())
    {
        const auto &i=plan.pipeline->instances.at(*pass.user_key);
        const auto id=static_cast<FixedRenderPassId>(*i.contract->native_key);
        if(id>=FixedRenderPassId::WorldTrace&&id<=FixedRenderPassId::WorldQuery)++world;
        EXPECT_NE(id,FixedRenderPassId::RayTracingPathTrace);
    }
    EXPECT_EQ(world,4);
    RenderFrameConditions loading;loading.world_irradiance_ready=false;
    const auto warmup=CompileRenderFramePlan(composed.artifact,catalog,CreateRenderFrameEnvironment(loading));
    ASSERT_TRUE(warmup.Succeeded());
    for(const auto &pass:warmup.compilation.graph->Passes())
    {
        const auto id=static_cast<FixedRenderPassId>(*warmup.pipeline->instances.at(*pass.user_key).contract->native_key);
        EXPECT_FALSE(id>=FixedRenderPassId::WorldTrace&&id<=FixedRenderPassId::WorldQuery);
    }
    env.features["world_updates"]=false;env.capabilities["world_irradiance"]=false;
    const auto fallback=CompileRenderFramePlan(composed.artifact,catalog,env);
    ASSERT_TRUE(fallback.Succeeded())<<(fallback.compilation.diagnostics.empty()?"":fallback.compilation.diagnostics.front().message);
    for(const auto &pass:fallback.compilation.graph->Passes())
    {
        const auto &i=fallback.pipeline->instances.at(*pass.user_key);
        const auto id=static_cast<FixedRenderPassId>(*i.contract->native_key);
        EXPECT_FALSE(id>=FixedRenderPassId::WorldTrace&&id<=FixedRenderPassId::WorldQuery);
        if(id==FixedRenderPassId::ScreenProbeGather||id==FixedRenderPassId::ScreenSpaceGiMasked)EXPECT_FALSE(i.bindings.inputs.contains("world"));
    }
}
