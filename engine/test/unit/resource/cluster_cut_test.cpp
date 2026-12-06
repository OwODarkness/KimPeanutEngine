#include <gtest/gtest.h>
#include <cmath>
#include "resource/cluster_cut.h"

using namespace kpengine;
namespace
{
    data::MeshData Surface()
    {
        data::MeshData m;
        for (uint32_t y = 0; y <= 24; ++y)
            for (uint32_t x = 0; x <= 24; ++x)
                m.vertices.push_back({{float(x) / 24, float(y) / 24, .15f * std::sin(float(x))},
                                      {0, 0, 1},
                                      {float(x) / 24, float(y) / 24},
                                      {1, 0, 0},
                                      {0, 1, 0}});
        for (uint32_t y = 0; y < 24; ++y)
            for (uint32_t x = 0; x < 24; ++x)
            {
                auto a = y * 25 + x;
                m.indices.insert(m.indices.end(), {a, a + 1, a + 25, a + 25, a + 1, a + 26});
            }
        m.sections = {{0, uint32_t(m.indices.size()), 0}};
        return m;
    }
} // namespace
TEST(ClusterCut, IndependentEvaluatorsAgreeAcrossProjectionScaleNearPlaneAndThresholds)
{
    const auto source = Surface();
    const auto p = resource::CookClusterGeometry(source);
    resource::ClusterCutView v;
    v.camera = {.5, .5, 4};
    for (bool ortho : {false, true})
        for (double distance : {.001, .2, 2., 50.})
            for (double scale : {.1, 1., 8.})
                for (double threshold : {0., .25, 1., 32., 10000.})
                {
                    v.orthographic = ortho;
                    v.camera[2] = distance;
                    v.scale = scale;
                    v.object_to_world = {scale, 0, 0, 0, 0, scale, 0, 0, 0, 0, scale, 0, 0, 0, 0, 1};
                    v.threshold = threshold;
                    const auto flat = resource::SelectClusterCutFlat(p, v),
                               bvh = resource::SelectClusterCutBvh(p, v);
                    ASSERT_EQ(flat, bvh);
                    EXPECT_NO_THROW(resource::ValidateClusterReplacementCoverage(p, flat));
                }
    v.scale = 1;
    v.object_to_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    v.camera = {.5, .5, 4};
    v.orthographic = false;
    for (const auto &g : p.groups)
    {
        v.threshold = resource::ClusterProjectedError(g.bounds, g.error, v);
        if (!std::isfinite(v.threshold))
            continue;
        EXPECT_EQ(resource::SelectClusterCutFlat(p, v), resource::SelectClusterCutBvh(p, v));
    }
}
TEST(ClusterCut, FullDetailHasExactCoverageAndSimplifiedBoundariesRemainLocked)
{
    const auto m = Surface();
    const auto p = resource::CookClusterGeometry(m);
    resource::ClusterCutView v;
    v.camera = {.5, .5, 8};
    v.full_detail = true;
    const auto full = resource::SelectClusterCutFlat(p, v);
    uint64_t indices = 0;
    for (auto c : full)
        indices += p.clusters[c].index_count;
    EXPECT_EQ(indices, m.indices.size());
    resource::ValidateClusterProduct(p, &m);
    const auto boundary = resource::ClusterCutBoundary(p, full);
    v.full_detail = false;
    for (double threshold : {.1, 1., 8., 128.})
    {
        v.threshold = threshold;
        const auto cut = resource::SelectClusterCutBvh(p, v);
        EXPECT_EQ(boundary, resource::ClusterCutBoundary(p, cut));
        EXPECT_NO_THROW(resource::ValidateClusterReplacementCoverage(p, cut));
    }
    auto incomplete = full;
    incomplete.pop_back();
    EXPECT_ANY_THROW(resource::ValidateClusterReplacementCoverage(p, incomplete));
    auto duplicate = full;
    duplicate.push_back(full.front());
    EXPECT_ANY_THROW(resource::ValidateClusterReplacementCoverage(p, duplicate));
}
TEST(ClusterCut, InvalidViewsAndNonuniformTransformsFailAdmission)
{
    const auto p = resource::CookClusterGeometry(Surface());
    resource::ClusterCutView v;
    v.scale = -1;
    EXPECT_ANY_THROW(resource::SelectClusterCutFlat(p, v));
    v.scale = 1;
    v.object_to_world[0] = 2;
    EXPECT_ANY_THROW(resource::SelectClusterCutBvh(p, v));
}

TEST(ClusterCut, CoincidentDisconnectedOppositeSheetsRetainBoundaryMultiplicity)
{
    kpengine::data::MeshData mesh;
    mesh.vertices = {{{0, 0, 0}}, {{1, 0, 0}}, {{0, 1, 0}}, {{0, 0, 0}}, {{1, 0, 0}}, {{0, 1, 0}}};
    mesh.indices = {0, 1, 2, 3, 5, 4};
    mesh.sections = {{0, 6, 0}};
    const auto p = resource::CookClusterGeometry(mesh);
    resource::ClusterCutView v;
    v.full_detail = true;
    EXPECT_EQ(resource::ClusterCutBoundary(p, resource::SelectClusterCutFlat(p, v)).size(), 6);
}
