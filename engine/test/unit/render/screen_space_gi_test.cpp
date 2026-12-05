#include <gtest/gtest.h>
#include <limits>
#include "render/gi/screen_space_gi.h"
#include "render/gi/gi_inputs.h"
#include "render/render_pass_declaration.h"
#include "render/render_graph/pipeline_compiler.h"
#include "render/render_graph/pipeline_composition.h"
#include "../../support/ssgi_trace_reference.h"
#include "../../support/production_pipeline_fixture.h"

using namespace kpengine;
using namespace kpengine::render;

TEST(ScreenSpaceGiTest, BoundedSettingsAndOddPayload)
{
    ScreenSpaceGiSettings settings; EXPECT_TRUE(settings.Valid());
    settings.rays=33; EXPECT_FALSE(settings.Valid()); settings.rays=0; EXPECT_FALSE(settings.Valid());
    settings.rays=8; settings.steps=257; EXPECT_FALSE(settings.Valid()); settings.steps=64;
    settings.distance=std::numeric_limits<float>::quiet_NaN(); EXPECT_FALSE(settings.Valid());
    EXPECT_EQ(ScreenSpaceGiSettings::PayloadBytes(3,5),360u);
    EXPECT_EQ(ScreenSpaceGiSettings::PayloadBytes(0,5),0u);
    EXPECT_EQ(ScreenSpaceGiSettings::OriginBias(1000),.05f);
    EXPECT_EQ(ScreenSpaceGiSettings::OriginBias(.1f),.01f);
    EXPECT_EQ(ScreenSpaceGiSettings::Thickness(1000),.1f);
}

TEST(ScreenSpaceGiTest, AdmitsOnlyImplementedNativeEstimator)
{
    for(auto mode:{RealtimeGiMode::Off,RealtimeGiMode::Ssgi,RealtimeGiMode::ScreenProbes,RealtimeGiMode::WorldIrradiance})
    {
        EXPECT_EQ(ResolveGiMode(GiInputSettings{mode}),RealtimeGiMode::Off);
        EXPECT_EQ(ResolveGiMode(GiInputSettings{mode},true),mode==RealtimeGiMode::Ssgi?mode:RealtimeGiMode::Off);
    }
}

TEST(ScreenSpaceGiTest, UnknownTermsKeepFullDenominatorWithoutDimmingKnownTermsTwice)
{
    constexpr float pi=3.14159265358979323846f;
    const auto rho=GiDiffuseReflectance({.8f,.8f,.8f},0);
    const Vector3f beauty{1,1,1},fallback{.1f,.1f,.1f};
    const auto all_unknown=ComposeGiIrradiance(beauty,fallback,{.8f,.8f,.8f},0,
        {pi*.1f/rho.x_,pi*.1f/rho.y_,pi*.1f/rho.z_},1);
    EXPECT_NEAR(all_unknown.x_,1,1e-6f);
    const Vector3f estimate{pi*(4+6*.1f/rho.x_)/8,pi*(6*.1f/rho.y_)/8,pi*(6*.1f/rho.z_)/8};
    const auto result=ComposeGiIrradiance(beauty,fallback,{.8f,.8f,.8f},0,estimate,1);
    EXPECT_NEAR(result.x_,1+.25f*(rho.x_*2-.1f),1e-6f);
    EXPECT_NEAR(result.y_,.975f,1e-6f);
    EXPECT_FLOAT_EQ(ComposeGiIrradiance(beauty,{}, {.8f,.8f,.8f},1,estimate,1).x_,1);
}

TEST(ScreenSpaceGiTest, HierarchyAgreesWithIndependentPixelSlabOracle)
{
    for(const auto dimensions:{std::pair{17u,13u},{1u,19u},{19u,1u}})
    {
        const auto [width,height]=dimensions;
        test::SsgiReferenceGrid grid{width,height,std::vector<float>(width*height),std::vector<bool>(width*height,true)};
        for(uint32_t i=0;i<grid.depths.size();++i)
        { if(i%5)grid.depths[i]=float(1+(i*7)%9)*.3f; if(i%13==0)grid.front_facing[i]=false; }
        for(bool perspective:{false,true}) for(int i=0;i<20;++i)
        {
            test::SsgiReferenceRay ray{{.03,double(i+.5)/20},{.98,double(20-i-.5)/20},.2,5,perspective};
            const auto brute=test::SsgiBruteReference(grid,ray),hierarchy=test::SsgiHierarchyReference(grid,ray);
            EXPECT_EQ(brute.pixel,hierarchy.pixel);
            if(brute.pixel>=0)EXPECT_NEAR(brute.parameter,hierarchy.parameter,1e-7);
        }
    }
}

TEST(ScreenSpaceGiTest, EmptyBackfacesAndThinEdgeStayExplicit)
{
    test::SsgiReferenceGrid grid{5,3,std::vector<float>(15),std::vector<bool>(15,true)};
    test::SsgiReferenceRay ray{{.01,.9},{.99,.9},.1,4,false};
    EXPECT_EQ(test::SsgiHierarchyReference(grid,ray).pixel,-1);
    grid.depths[14]=3.5f; EXPECT_EQ(test::SsgiHierarchyReference(grid,ray).pixel,14);
    grid.front_facing[14]=false; EXPECT_EQ(test::SsgiHierarchyReference(grid,ray).pixel,-1);
}

TEST(ScreenSpaceGiTest, ComposedGraphCullsUnusedSourceCompositionAndKeepsPostProcessing)
{
    const auto catalog=CreateRenderFramePassCatalog();
    const auto composed=ComposePipelineArtifact(test::LoadPipelineRoot("pipeline/gi2.renderpipeline"),catalog);
    ASSERT_TRUE(composed) << (composed.diagnostics.empty()?"":composed.diagnostics.front().message);
    RenderFrameConditions conditions; conditions.temporal_aa=true;
    auto environment=CreateRenderFrameEnvironment(conditions);environment.width=127;environment.height=71;
    const auto plan=CompileRenderFramePlan(composed.artifact,catalog,environment);
    ASSERT_TRUE(plan.Succeeded()) << (plan.compilation.diagnostics.empty()?"":plan.compilation.diagnostics.front().message);
    uint32_t trace=0,filter=0,resolve=0,compose=0,source=0,taa=0,tone=0;
    for(const auto &pass:plan.compilation.graph->Passes())
    {
        const auto id=static_cast<FixedRenderPassId>(*plan.pipeline->instances.at(*pass.user_key).contract->native_key);
        EXPECT_NE(id,FixedRenderPassId::GiIrradiance); EXPECT_NE(id,FixedRenderPassId::GiCompose);
        trace+=id==FixedRenderPassId::ScreenSpaceGiTrace;filter+=id==FixedRenderPassId::ScreenSpaceGiFilter;
        resolve+=id==FixedRenderPassId::ScreenSpaceGiResolve;compose+=id==FixedRenderPassId::ScreenSpaceGiCompose;
        source+=id==FixedRenderPassId::GiLighting;taa+=id==FixedRenderPassId::TemporalAaResolve;tone+=id==FixedRenderPassId::ToneMap;
    }
    EXPECT_EQ(trace,1u);EXPECT_EQ(filter,2u);EXPECT_EQ(resolve,1u);EXPECT_EQ(compose,1u);EXPECT_EQ(source,1u);EXPECT_EQ(taa,1u);EXPECT_EQ(tone,1u);
    environment.capabilities["ssgi"]=false;
    EXPECT_FALSE(CompileRenderFramePlan(composed.artifact,catalog,environment).Succeeded());
}
