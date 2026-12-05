#include <gtest/gtest.h>
#include "render/ray_tracing/ray_tracing_scene.h"
#include "render/passes/scene_draw_recorder.h"
#include "render/render_world/render_world.h"
#include "render/light/light_world.h"
#include "../../support/fake_render_backend.h"

namespace
{
    class DemandProbe final : public kpengine::graphics::RayTracingResourceOwner
    {
    public:
        mutable unsigned support_queries = 0;
        bool IsSupported() const noexcept override { ++support_queries; return true; }
        kpengine::graphics::AccelerationStructureHandle CreateAccelerationStructure(const kpengine::graphics::RayTracingAccelerationStructureDesc &) override { ADD_FAILURE(); return {}; }
        bool DestroyAccelerationStructure(kpengine::graphics::AccelerationStructureHandle) override { return true; }
        kpengine::graphics::RayTracingPipelineHandle CreateRayTracingPipeline(const kpengine::graphics::RayTracingPipelineDesc &) override { ADD_FAILURE(); return {}; }
        bool DestroyRayTracingPipeline(kpengine::graphics::RayTracingPipelineHandle) override { return true; }
        kpengine::graphics::RayTracingBufferReferenceTableHandle CreateRayTracingBufferReferenceTable(kpengine::graphics::RayTracingBufferReferenceTableDesc) override { ADD_FAILURE(); return {}; }
        bool DestroyRayTracingBufferReferenceTable(kpengine::graphics::RayTracingBufferReferenceTableHandle) override { return true; }
        kpengine::graphics::DescriptorSetHandle CreateRayTracingResourceBindingSet(kpengine::graphics::RayTracingPipelineHandle, const kpengine::graphics::RayTracingResourceBindingSetDesc &) override { ADD_FAILURE(); return {}; }
        bool DestroyRayTracingResourceBindingSet(kpengine::graphics::DescriptorSetHandle) override { return true; }
        void CollectCompleted(uint64_t) override {}
        void RetireSubmitted(uint64_t) override {}
        kpengine::graphics::RayTracingResourceProfileCounters GetProfileCounters() const noexcept override { return {}; }
        void ResetProfileCounters() noexcept override {}
    };
}

TEST(RayTracingSceneTest, InactiveFramesSkipRtPreparationAndResumeOnDemand)
{
    using namespace kpengine;
    using namespace kpengine::render;
    DemandProbe owner;
    auto probe = std::make_shared<test::BackendProbe>(); probe->ray_tracing_owner = &owner;
    test::FakeBackend backend(probe);
    RenderWorld world;
    SceneDrawRecorder draws;
    RayTracingScene scene;
    ASSERT_TRUE(scene.Prepare({backend, &world, draws, nullptr, nullptr, false, false}));
    EXPECT_EQ(owner.support_queries, 0);
    EXPECT_FALSE(scene.View().top_level.IsValid());
    EXPECT_FALSE(scene.View().blas_build_required); EXPECT_FALSE(scene.View().tlas_build_required);
    ASSERT_TRUE(scene.Prepare({backend, &world, draws, nullptr, nullptr, false, true}));
    EXPECT_GT(owner.support_queries, 0);
    const auto queried = owner.support_queries;
    ASSERT_TRUE(scene.Prepare({backend, &world, draws, nullptr, nullptr, false, false}));
    scene.CommitSubmittedFrame(false);
    EXPECT_EQ(owner.support_queries, queried);
    EXPECT_FALSE(scene.EnsureReferenceTable(owner, {}).succeeded);
    EXPECT_TRUE(scene.View().instances.empty());
    scene.Cleanup(&backend);
}

TEST(RayTracingSceneTest, WorldLightConsumerAdmitsTheFullBoundedListWithPathTracingOff)
{
    using namespace kpengine;
    using namespace kpengine::render;
    DemandProbe owner;auto probe=std::make_shared<test::BackendProbe>();probe->ray_tracing_owner=&owner;
    test::FakeBackend backend(probe);RenderWorld world;SceneDrawRecorder draws;RayTracingScene scene;
    ASSERT_TRUE(scene.Prepare({backend,&world,draws,nullptr,nullptr,true,true}));
    std::vector<Light> lights(259);
    for(uint32_t i=0;i<lights.size();++i)
    {lights[i].desc.enabled=true;lights[i].desc.type=LightType::Point;lights[i].desc.type_data=PointLightData{{float(i),2,0},8};}
    scene.PrepareLights(lights,true,1024);
    ASSERT_EQ(scene.View().path_lights.size(),259);EXPECT_FLOAT_EQ(scene.View().path_lights.back().position_or_type.x_,258);
    scene.PrepareLights(lights,true);EXPECT_EQ(scene.View().path_lights.size(),128);
    scene.PrepareLights(lights,false);EXPECT_TRUE(scene.View().path_lights.empty());
    scene.Cleanup(&backend);
}
