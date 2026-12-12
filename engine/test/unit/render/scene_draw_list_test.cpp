#include <cstdint>
#include <limits>

#include <gtest/gtest.h>

#include "render/render_world/scene_draw_list.h"

namespace
{
    using kpengine::graphics::PipelineHandle;
    using kpengine::render::SceneDrawItem;
    using kpengine::render::SceneDrawListBuilder;

    SceneDrawItem MakeItem(uint32_t pipeline_id, uint32_t material_id, uint32_t mesh_id)
    {
        SceneDrawItem item{};
        item.pipeline = {pipeline_id, 0};
        item.proxy.material = {material_id, 0};
        item.proxy.mesh = {mesh_id, 0};
        return item;
    }
}

TEST(SceneDrawListTest, SortsOpaqueItemsByPipelineThenMaterialThenMesh)
{
    std::vector<SceneDrawItem> items{
        MakeItem(2, 1, 1),
        MakeItem(1, 3, 1),
        MakeItem(1, 2, 2),
        MakeItem(1, 2, 1),
        MakeItem(1, 2, 1),
    };
    items[3].section_index = 1;
    items[4].section_index = 0;

    SceneDrawListBuilder::SortOpaque(items);

    ASSERT_EQ(items.size(), 5);
    EXPECT_EQ(items[0].pipeline.id, 1);
    EXPECT_EQ(items[0].proxy.material.id, 2);
    EXPECT_EQ(items[0].proxy.mesh.id, 1);
    EXPECT_EQ(items[0].section_index, 0U);
    EXPECT_EQ(items[1].pipeline.id, 1);
    EXPECT_EQ(items[1].proxy.material.id, 2);
    EXPECT_EQ(items[1].proxy.mesh.id, 1);
    EXPECT_EQ(items[1].section_index, 1U);
    EXPECT_EQ(items[2].pipeline.id, 1);
    EXPECT_EQ(items[2].proxy.material.id, 2);
    EXPECT_EQ(items[2].proxy.mesh.id, 2);
    EXPECT_EQ(items[3].proxy.material.id, 3);
    EXPECT_EQ(items[4].pipeline.id, 2);
}

TEST(SceneDrawListTest, SortsOpaqueItemsFrontToBackWithDeterministicTieBreak)
{
    std::vector<SceneDrawItem> items{
        MakeItem(2, 1, 1),
        MakeItem(1, 3, 1),
        MakeItem(1, 2, 2),
    };
    items[0].proxy.world_bounds = {{0.f, 0.f, -10.f}, {1.f, 1.f, -9.f}};
    items[1].proxy.world_bounds = {{0.f, 0.f, -2.f}, {1.f, 1.f, -1.f}};
    items[2].proxy.world_bounds = {{0.f, 0.f, -2.f}, {1.f, 1.f, -1.f}};

    SceneDrawListBuilder::SortOpaqueFrontToBack(items, {0.f, 0.f, 0.f},
                                                 {0.f, 0.f, -1.f});

    ASSERT_EQ(items.size(), 3);
    EXPECT_EQ(items[0].proxy.material.id, 2);
    EXPECT_EQ(items[1].proxy.material.id, 3);
    EXPECT_EQ(items[2].proxy.material.id, 1);
}

TEST(SceneDrawListTest, SortsAlphaBySectionDepthAndPreservesEqualDepthOrder)
{
    std::vector<SceneDrawItem> items{
        MakeItem(1, 1, 1), MakeItem(3, 3, 1), MakeItem(2, 2, 1), MakeItem(4, 4, 1)};
    // The first section is farthest radially but nearest on the camera axis.
    items[0].proxy.world_bounds = {{-2.f, 0.f, 90.f}, {-1.f, 1.f, 91.f}};
    items[1].proxy.world_bounds = {{-9.f, 0.f, 0.f}, {-8.f, 1.f, 1.f}};
    items[2].proxy.world_bounds = {{-10.f, 0.f, 0.f}, {-7.f, 1.f, 1.f}};
    items[3].proxy.world_bounds = {{-5.f, 0.f, 0.f}, {-4.f, 1.f, 1.f}};
    SceneDrawListBuilder::SortAlphaBackToFront(items, {1.f, 0.f, 0.f}, {-1.f, 0.f, 0.f});

    ASSERT_EQ(items.size(), 4u);
    EXPECT_EQ(items[0].proxy.material.id, 3);
    EXPECT_EQ(items[1].proxy.material.id, 2);
    EXPECT_EQ(items[2].proxy.material.id, 4);
    EXPECT_EQ(items[3].proxy.material.id, 1);
}

TEST(SceneDrawListTest, HeterogeneousStatesRemainScalarAndExplainTheirBoundary)
{
    std::vector<SceneDrawItem> items;
    for (uint32_t i = 0; i < 288; ++i)
    {
        auto item = MakeItem(1, i + 1, 3);
        item.proxy.handle = {i, 1}; item.instanced_pipeline = {4, 1};
        items.push_back(item);
    }
    const auto batches = SceneDrawListBuilder::BuildBatches(items, true);
    ASSERT_EQ(batches.size(), items.size());
    for (size_t i = 0; i < batches.size(); ++i)
    {
        EXPECT_EQ(batches[i].first, i);
        EXPECT_EQ(batches[i].count, 1);
        EXPECT_EQ(batches[i].reason, i + 1 == batches.size()
            ? kpengine::render::SceneBatchBreak::End : kpengine::render::SceneBatchBreak::Material);
    }
}

TEST(SceneDrawListTest, InstancesOnlyExactAdmittedStateAndSplitsAtPortableCapacity)
{
    std::vector<SceneDrawItem> items(130, MakeItem(1, 2, 3));
    for (uint32_t i = 0; i < items.size(); ++i)
    { items[i].proxy.handle = {i, 1}; items[i].instanced_pipeline = {4, 1}; }
    const auto batches = SceneDrawListBuilder::BuildBatches(items, true);
    ASSERT_EQ(batches.size(), 3);
    EXPECT_EQ(batches[0].count, 64);
    EXPECT_EQ(batches[0].reason, kpengine::render::SceneBatchBreak::Capacity);
    EXPECT_EQ(batches[1].first, 64);
    EXPECT_EQ(batches[1].count, 64);
    EXPECT_EQ(batches[2].first, 128);
    EXPECT_EQ(batches[2].count, 2);
    EXPECT_EQ(batches[2].reason, kpengine::render::SceneBatchBreak::End);
    EXPECT_EQ(SceneDrawListBuilder::BuildBatches(items, false).size(), items.size());

    auto changed = items[0];
    for (auto &field : {&changed.pipeline.generation, &changed.proxy.material.generation,
                       &changed.proxy.mesh.generation, &changed.instanced_pipeline.generation})
    {
        ++*field;
        EXPECT_FALSE(SceneDrawListBuilder::CanInstanceTogether(items[0], changed));
        --*field;
    }
    changed.section_index = 2;
    EXPECT_FALSE(SceneDrawListBuilder::CanInstanceTogether(items[0], changed));
}

TEST(SceneDrawListTest, KeepsMirroredSingularAndUnadvertisedInstancesSeparate)
{
    auto a = MakeItem(1, 2, 3); a.proxy.handle = {1, 1}; a.instanced_pipeline = {4, 1};
    auto b = a; b.proxy.handle = {2, 1};
    b.proxy.world_transform.scale_.x_ = -1.0f;
    EXPECT_FALSE(SceneDrawListBuilder::CanInstanceTogether(a, b));
    a.proxy.world_transform.scale_.x_ = -1.0f;
    EXPECT_TRUE(SceneDrawListBuilder::CanInstanceTogether(a, b));
    b.proxy.world_transform.scale_.x_ = 0.0f;
    EXPECT_FALSE(SceneDrawListBuilder::CanInstanceTogether(a, b));
    b.proxy.world_transform.scale_.x_ = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(SceneDrawListBuilder::CanInstanceTogether(a, b));
    b = a; b.instanced_pipeline = {};
    EXPECT_FALSE(SceneDrawListBuilder::CanInstanceTogether(a, b));
    b = a; b.proxy.flags.opaque = false;
    EXPECT_FALSE(SceneDrawListBuilder::CanInstanceTogether(a, b));
}

TEST(SceneDrawListTest, StateAndDepthBucketPoliciesHaveDeterministicOrdering)
{
    using kpengine::render::OpaqueDrawPolicy;
    std::vector<SceneDrawItem> items{MakeItem(2, 1, 1), MakeItem(1, 1, 1), MakeItem(1, 1, 1)};
    items[0].proxy.world_transform.position_.z_ = -1;
    items[1].proxy.world_transform.position_.z_ = -30;
    items[2].proxy.world_transform.position_.z_ = -2;
    items[1].proxy.handle = {8, 1}; items[2].proxy.handle = {7, 1};
    auto state = items;
    SceneDrawListBuilder::SortOpaqueByPolicy(state, {}, {0, 0, -1}, OpaqueDrawPolicy::State);
    EXPECT_EQ(state[0].proxy.handle.id, 7);
    EXPECT_EQ(state[1].proxy.handle.id, 8);
    SceneDrawListBuilder::SortOpaqueByPolicy(items, {}, {0, 0, -1}, OpaqueDrawPolicy::DepthBucket);
    EXPECT_EQ(items[0].proxy.handle.id, 7);
    EXPECT_EQ(items[1].pipeline.id, 2);
    EXPECT_EQ(items[2].proxy.handle.id, 8);
}
