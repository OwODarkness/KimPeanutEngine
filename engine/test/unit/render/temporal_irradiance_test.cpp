#include <gtest/gtest.h>
#include <limits>
#include "render/gi/temporal_irradiance.h"
#include "render/passes/temporal_irradiance_pass.h"
#include "render/render_scene_coordinator.h"
#include "render/render_graph/pipeline_composition.h"
#include "render/render_graph/pipeline_compiler.h"
#include "../../support/production_pipeline_fixture.h"

using namespace kpengine;
using namespace kpengine::render;

TEST(TemporalIrradianceTest, RigidMotionRetainsHistoryWithBoundedAcceptedFrameReactivity)
{
    RenderWorld world;
    MeshProxyDesc desc; desc.mesh = {1, 0};
    const auto handle = world.EnqueueCreate(desc); world.ApplyPendingCommands();
    RenderSceneFrameInput input{world, {}, RenderCamera{}, {}, {}, {}};
    GiSubmittedHistory state;
    state.BeginFrame(BuildGiSceneRevision(input, 1), {}, true); state.Recorded(); state.Commit(true);
    const auto resets = state.ResetCount();
    desc.world_transform.position_.x_ = .1f;
    ASSERT_TRUE(world.EnqueueUpdate(handle, desc)); world.ApplyPendingCommands();
    const auto revision = BuildGiSceneRevision(input, 1);
    float stale_fraction = 1;
    for (unsigned frame = 0; frame < 4; ++frame)
    {
        state.BeginFrame(revision, {}, true);
        EXPECT_TRUE(state.Valid()); EXPECT_EQ(state.ResetCount(), resets);
        EXPECT_EQ(state.GeometryReactiveFrames(), 4-frame);
        stale_fraction *= state.HistoryWeight();
        state.Recorded(); state.Commit(true);
    }
    EXPECT_LE(stale_fraction, .0625f);
    EXPECT_EQ(state.GeometryReactiveFrames(), 0); EXPECT_FLOAT_EQ(state.HistoryWeight(), .9f);
    for (uint64_t motion = revision.geometry+1; motion < revision.geometry+9; ++motion)
    {
        auto next = revision; next.geometry = motion;
        state.BeginFrame(next, {}, true); EXPECT_TRUE(state.Valid());
        EXPECT_FLOAT_EQ(state.HistoryWeight(), .5f);
        state.Recorded(); state.Commit(true);
        EXPECT_EQ(state.ResetCount(), resets);
    }
    state.BeginFrame(revision, {}, true); state.Recorded(); state.Commit(false);
    EXPECT_FALSE(state.Valid()); EXPECT_EQ(state.GeometryReactiveFrames(), 0);
}

TEST(TemporalIrradianceTest, MotionDoesNotHideStructuralMaterialOrLightInvalidation)
{
    GiSubmittedHistory state;
    state.BeginFrame({1,1,1,1,1}, {}, true); state.Recorded(); state.Commit(true);
    state.BeginFrame({1,1,1,1,2}, {}, true);
    EXPECT_TRUE(state.Valid()); EXPECT_FLOAT_EQ(state.HistoryWeight(), .5f);
    state.Recorded(); state.Commit(true);
    state.BeginFrame({2,1,1,1,3}, {}, true);
    EXPECT_FALSE(state.Valid()); EXPECT_EQ(state.ResetReason(), GiHistoryReset::Scene);
    state.Recorded(); state.Commit(true);
    state.BeginFrame({2,2,1,1,4}, {}, true); EXPECT_FALSE(state.Valid());
    state.Recorded(); state.Commit(true);
    state.BeginFrame({2,2,2,1,5}, {}, true); EXPECT_FALSE(state.Valid());
}

TEST(TemporalIrradianceTest, ReprojectsSelectedReceiverWithJitterRemovedExactlyOnce)
{
    const auto uv = GiPreviousReceiverUv({.45f,.62f},{.07f,-.13f},{.001f,-.002f},{-.003f,.004f});
    EXPECT_NEAR(uv.x_,.516f,1e-6f); EXPECT_NEAR(uv.y_,.496f,1e-6f);
}

TEST(TemporalIrradianceTest, ComparesPreviousViewDepthAndRejectsIncompatibleIndividualTaps)
{
    EXPECT_TRUE(GiCompatibleHistoryTap(4,4.01f,.99f,.01f,true));
    EXPECT_FALSE(GiCompatibleHistoryTap(4,7,.99f,0,true));
    EXPECT_FALSE(GiCompatibleHistoryTap(4,4,.8f,0,true));
    EXPECT_FALSE(GiCompatibleHistoryTap(4,4,1,.2f,true));
    EXPECT_FALSE(GiCompatibleHistoryTap(4,4,1,0,false));
    EXPECT_FALSE(GiCompatibleHistoryTap(0,0,1,0,true));
    EXPECT_FALSE(GiCompatibleHistoryTap(4,std::numeric_limits<float>::quiet_NaN(),1,0,true));
}

TEST(TemporalIrradianceTest, OddExtentReprojectionKeepsTheOriginalTwoByTwoFootprints)
{
    const auto grid=GiHistoryGridPosition({124.5f/127,66.5f/71},127,71);
    EXPECT_NEAR(grid.x_,61.75f,1e-5f);EXPECT_NEAR(grid.y_,32.75f,1e-5f);
    const auto one=GiHistoryGridPosition({.5f,.5f},1,1);
    EXPECT_FLOAT_EQ(one.x_,-.25f);EXPECT_FLOAT_EQ(one.y_,-.25f);
}

TEST(TemporalIrradianceTest, BoundsBlendAndReducesReuseForMissingTapsMotionAndInnovation)
{
    const auto weight=GiHistoryBlend(16,.9f,1,1,0,0);
    EXPECT_FLOAT_EQ(weight,.9f);
    EXPECT_LT(GiHistoryBlend(16,.9f,.25f,1,0,0),weight);
    EXPECT_LT(GiHistoryBlend(16,.9f,1,0,0,0),weight);
    EXPECT_LT(GiHistoryBlend(16,.9f,1,1,32,0),weight);
    EXPECT_LT(GiHistoryBlend(16,.9f,1,1,0,1),weight);
    EXPECT_EQ(GiHistoryBlend(0,.9f,1,1,0,0),0);
}

TEST(TemporalIrradianceTest, OnlyRecordedAcceptedSubmissionPublishesHistoryAndPhase)
{
    GiSubmittedHistory state;
    state.BeginFrame({1,1,1,1},{},false);
    state.Commit(true);EXPECT_FALSE(state.Valid());EXPECT_EQ(state.Phase(),0);
    state.Recorded();state.Commit(true);
    EXPECT_TRUE(state.Valid());EXPECT_EQ(state.ReadIndex(),1);EXPECT_EQ(state.Phase(),1);
    state.BeginFrame({1,1,1,1},{},true);state.Recorded();state.Commit(false);
    EXPECT_FALSE(state.Valid());EXPECT_EQ(state.ReadIndex(),1);EXPECT_EQ(state.Phase(),1);
    EXPECT_EQ(state.SubmittedFrames(),1);EXPECT_EQ(state.ResetReason(),GiHistoryReset::Rejected);
    state.BeginFrame({1,1,1,1},{},true);state.Recorded();state.Commit(true);
    EXPECT_TRUE(state.Valid());EXPECT_EQ(state.ReadIndex(),0);EXPECT_EQ(state.Phase(),2);
}

TEST(TemporalIrradianceTest, InvalidatesSceneCutsDisableAndExtentWithoutSharingCandidateState)
{
    GiSubmittedHistory a,b; TemporalIrradianceSettings settings;
    const auto submit=[&](GiSubmittedHistory &s,GiSceneRevision revision) {s.BeginFrame(revision,settings,true);s.Recorded();s.Commit(true);};
    submit(a,{1,1,1,1});EXPECT_TRUE(a.Valid());EXPECT_FALSE(b.Valid());
    for(const auto key:{GiSceneRevision{2,1,1,1},{2,2,1,1},{2,2,2,1},{2,2,2,2}})
    {a.BeginFrame(key,settings,true);EXPECT_FALSE(a.Valid());submit(a,key);}
    a.BeginFrame({2,2,2,2},settings,false);EXPECT_FALSE(a.Valid());
    submit(a,{2,2,2,2});a.Invalidate(GiHistoryReset::Extent);EXPECT_FALSE(a.Valid());
    settings.enabled=false;submit(a,{2,2,2,2});EXPECT_FALSE(a.Valid());
    EXPECT_EQ(b.SubmittedFrames(),0);EXPECT_EQ(b.Phase(),0);
}

TEST(TemporalIrradianceTest, FrozenSequenceAndSettingsChangesHaveExplicitState)
{
    GiSubmittedHistory state; TemporalIrradianceSettings settings;settings.rotate_sequence=false;
    for(int i=0;i<20;++i){state.BeginFrame({1,1,1,1},settings,true);state.Recorded();state.Commit(true);}
    EXPECT_EQ(state.Phase(),0);EXPECT_EQ(state.SubmittedFrames(),20);EXPECT_TRUE(state.Valid());
    settings.max_samples=4;state.BeginFrame({1,1,1,1},settings,true);EXPECT_FALSE(state.Valid());
    settings.max_samples=17;EXPECT_FALSE(settings.Valid());settings.max_samples=16;settings.history_weight=1;EXPECT_FALSE(settings.Valid());
}

TEST(TemporalIrradianceTest, HistoryPayloadAndMixedPrecisionGuidesAreBounded)
{
    const auto desc=TemporalIrradiancePass::DescribeHistory(3,5);
    ASSERT_EQ(desc.color_attachments.size(),4);
    EXPECT_EQ(desc.color_attachments[2].format,TextureFormat::TEXTURE_FORMAT_RGBA16F);
    EXPECT_EQ(desc.color_attachments[3].format,TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM);
    EXPECT_EQ(GiSubmittedHistory::PayloadBytes(1920,1080),29030400);
    EXPECT_EQ(GiSubmittedHistory::PayloadBytes(3,5),336);
    EXPECT_EQ(GiSubmittedHistory::PayloadBytes(4097,1),0);
}

TEST(TemporalIrradianceTest, LightRevisionChangesOnlyAtTheOwnedDrainBoundary)
{
    LightWorld world;const auto first=world.GetRevision();LightDesc light;
    const auto handle=world.EnqueueCreate(light);EXPECT_EQ(world.GetRevision(),first);
    world.ApplyPendingCommands();const auto created=world.GetRevision();EXPECT_GT(created,first);
    world.ApplyPendingCommands();EXPECT_EQ(world.GetRevision(),created);
    light.intensity=0;ASSERT_TRUE(world.EnqueueUpdate(handle,light));world.ApplyPendingCommands();
    const auto updated=world.GetRevision();EXPECT_GT(updated,created);
    ASSERT_TRUE(world.EnqueueDestroy(handle));world.ApplyPendingCommands();EXPECT_GT(world.GetRevision(),updated);
    const auto destroyed=world.GetRevision();world.Clear();EXPECT_GT(world.GetRevision(),destroyed);
}

TEST(TemporalIrradianceTest, SyntheticInputsHaveLightAndEnvironmentInvalidationWithoutARevisionOwner)
{
    RenderWorld world;RenderSceneFrameInput input{world,{},RenderCamera{}, {}, {}, {}};
    const auto first=BuildGiSceneRevision(input,1);LightDesc desc;input.lights.push_back({{},desc});
    const auto lit=BuildGiSceneRevision(input,1);EXPECT_NE(first,lit);
    input.lights[0].desc.intensity=7;EXPECT_NE(lit,BuildGiSceneRevision(input,1));
    const auto current=BuildGiSceneRevision(input,1);EXPECT_NE(current,BuildGiSceneRevision(input,2));
    input.light_revision=123;const auto versioned=BuildGiSceneRevision(input,1);
    EXPECT_EQ(versioned.lights,123);input.environment=EnvironmentSourceDesc{};
    EXPECT_NE(versioned,BuildGiSceneRevision(input,1));
}

TEST(TemporalIrradianceTest, GraphUsesSeparateHalfResolutionReadWriteProvidersBeforeSpatialFiltering)
{
    const auto catalog=CreateRenderFramePassCatalog();
    const auto composed=ComposePipelineArtifact(test::LoadPipelineRoot("pipeline/gi3.renderpipeline"),catalog);
    ASSERT_TRUE(composed)<<(composed.diagnostics.empty()?"":composed.diagnostics.front().message);
    auto env=CreateRenderFrameEnvironment({});env.width=127;env.height=71;
    EXPECT_EQ(env.providers.at("ssgi.history").frame_extent_shift,1);
    EXPECT_FALSE(env.providers.at("ssgi.history").writable);EXPECT_TRUE(env.providers.at("ssgi.output").writable);
    const auto plan=CompileRenderFramePlan(composed.artifact,catalog,env);
    ASSERT_TRUE(plan.Succeeded())<<(plan.compilation.diagnostics.empty()?"":plan.compilation.diagnostics.front().message);
    size_t index=0,trace=0,temporal=0,filter=0;bool found=false;
    for(const auto &pass:plan.compilation.graph->Passes())
    {
        const auto id=static_cast<FixedRenderPassId>(*plan.pipeline->instances.at(*pass.user_key).contract->native_key);
        if(id==FixedRenderPassId::ScreenSpaceGiTrace)trace=index;
        if(id==FixedRenderPassId::TemporalIrradiance){temporal=index;found=true;}
        if(id==FixedRenderPassId::ScreenSpaceGiFilter&&!filter)filter=index;
        ++index;
    }
    EXPECT_TRUE(found);EXPECT_LT(trace,temporal);EXPECT_LT(temporal,filter);
    env.capabilities["ssgi"]=false;EXPECT_FALSE(CompileRenderFramePlan(composed.artifact,catalog,env).Succeeded());
}
