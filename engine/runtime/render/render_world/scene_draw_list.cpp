#include "render/render_world/scene_draw_list.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace kpengine::render
{
    namespace
    {
        float SectionDepth(const SceneDrawItem &item, const Vector3f &camera_position,
                           const Vector3f &forward)
        {
            const auto &bounds = item.proxy.world_bounds;
            const Vector3f center = bounds.IsValid() ? (bounds.min_ + bounds.max_) * 0.5f
                                                     : item.proxy.world_transform.position_;
            const float depth = (center - camera_position).DotProduct(forward);
            return std::isfinite(depth) ? depth : std::numeric_limits<float>::max();
        }

        bool IsLessOpaqueBatchKey(const SceneDrawItem &lhs, const SceneDrawItem &rhs)
        {
            return std::tie(lhs.pipeline.id, lhs.pipeline.generation,
                            lhs.proxy.material.id, lhs.proxy.material.generation,
                            lhs.proxy.mesh.id, lhs.proxy.mesh.generation,
                            lhs.section_index, lhs.proxy.handle.id, lhs.proxy.handle.generation) <
                   std::tie(rhs.pipeline.id, rhs.pipeline.generation,
                            rhs.proxy.material.id, rhs.proxy.material.generation,
                            rhs.proxy.mesh.id, rhs.proxy.mesh.generation,
                            rhs.section_index, rhs.proxy.handle.id, rhs.proxy.handle.generation);
        }

        float Determinant(const SceneDrawItem &item)
        {
            const auto &scale = item.proxy.world_transform.scale_;
            return scale.x_ * scale.y_ * scale.z_;
        }

        bool InstanceEligible(const SceneDrawItem &item)
        {
            const float determinant = Determinant(item);
            return item.instanced_pipeline.IsValid() && item.proxy.handle.IsValid() &&
                   item.proxy.mesh.IsValid() && item.proxy.material.IsValid() &&
                   item.proxy.flags.opaque && item.proxy.flags.visible &&
                   std::isfinite(determinant) && determinant != 0.0f;
        }

        SceneBatchBreak StateBreak(const SceneDrawItem &a, const SceneDrawItem &b)
        {
            if (a.pipeline != b.pipeline || a.instanced_pipeline != b.instanced_pipeline) return SceneBatchBreak::Pipeline;
            if (a.proxy.material != b.proxy.material) return SceneBatchBreak::Material;
            if (a.proxy.mesh != b.proxy.mesh || a.section_index != b.section_index) return SceneBatchBreak::Geometry;
            return SceneBatchBreak::End;
        }

        bool SameBatch(const SceneDrawItem &a, const SceneDrawItem &b)
        {
            return StateBreak(a, b) == SceneBatchBreak::End && InstanceEligible(b) &&
                   std::signbit(Determinant(a)) == std::signbit(Determinant(b));
        }
    }

    std::vector<SceneDrawBatch> SceneDrawListBuilder::BuildBatches(
        const std::vector<SceneDrawItem> &items, bool enable_instancing)
    {
        std::vector<SceneDrawBatch> batches;
        batches.reserve(items.size());
        for (size_t first = 0; first < items.size();)
        {
            const auto &a = items[first];
            // Incompatible state needs no further per-instance transform checks.
            if (enable_instancing && a.instanced_pipeline.IsValid() &&
                a.proxy.flags.opaque && a.proxy.flags.visible && first + 1 < items.size())
            {
                const auto state = StateBreak(a, items[first + 1]);
                if (state != SceneBatchBreak::End)
                {
                    batches.push_back({first++, 1, state});
                    continue;
                }
            }
            uint32_t count = 1;
            if (enable_instancing && InstanceEligible(items[first]))
                while (count < kSceneInstanceBatchCapacity && first + count < items.size() &&
                       SameBatch(items[first], items[first + count])) ++count;
            auto reason = SceneBatchBreak::End;
            if (!enable_instancing) reason = SceneBatchBreak::Disabled;
            else if (!a.instanced_pipeline.IsValid()) reason = SceneBatchBreak::MissingAbi;
            else if (!a.proxy.flags.opaque || !a.proxy.flags.visible) reason = SceneBatchBreak::OrderedWork;
            else if (!InstanceEligible(a)) reason = SceneBatchBreak::InvalidTransform;
            else if (first + count < items.size())
            {
                const auto &b = items[first + count];
                if (!b.instanced_pipeline.IsValid()) reason = SceneBatchBreak::MissingAbi;
                else if (!b.proxy.flags.opaque || !b.proxy.flags.visible) reason = SceneBatchBreak::OrderedWork;
                else if (!InstanceEligible(b)) reason = SceneBatchBreak::InvalidTransform;
                else if (a.pipeline != b.pipeline || a.instanced_pipeline != b.instanced_pipeline) reason = SceneBatchBreak::Pipeline;
                else if (a.proxy.material != b.proxy.material) reason = SceneBatchBreak::Material;
                else if (a.proxy.mesh != b.proxy.mesh || a.section_index != b.section_index) reason = SceneBatchBreak::Geometry;
                else if (std::signbit(Determinant(a)) != std::signbit(Determinant(b))) reason = SceneBatchBreak::Winding;
                else reason = SceneBatchBreak::Capacity;
            }
            batches.push_back({first, count, reason});
            first += count;
        }
        return batches;
    }

    bool SceneDrawListBuilder::CanInstanceTogether(const SceneDrawItem &a, const SceneDrawItem &b)
    { return InstanceEligible(a) && SameBatch(a, b); }

    void SceneDrawListBuilder::SortOpaqueByPolicy(std::vector<SceneDrawItem> &items,
        const Vector3f &camera_position, const Vector3f &camera_forward, OpaqueDrawPolicy policy)
    {
        if (policy == OpaqueDrawPolicy::FrontToBack)
        { SortOpaqueFrontToBack(items, camera_position, camera_forward); return; }
        if (policy == OpaqueDrawPolicy::State) { SortOpaque(items); return; }
        const auto forward = camera_forward.GetSafetyNormalize();
        const auto bucket = [&](const SceneDrawItem &item) {
            const float depth = (item.proxy.world_transform.position_ - camera_position).DotProduct(forward);
            return std::isfinite(depth) ? std::floor(std::max(0.0f, depth) / 16.0f)
                                        : std::numeric_limits<float>::max();
        };
        std::stable_sort(items.begin(), items.end(), [&](const auto &a, const auto &b) {
            const float x = bucket(a), y = bucket(b);
            return x != y ? x < y : IsLessOpaqueBatchKey(a, b);
        });
    }

    void SceneDrawListBuilder::SortOpaque(std::vector<SceneDrawItem> &items)
    {
        std::sort(items.begin(), items.end(), IsLessOpaqueBatchKey);
    }

    void SceneDrawListBuilder::SortOpaqueFrontToBack(
        std::vector<SceneDrawItem> &items, const Vector3f &camera_position,
        const Vector3f &camera_forward)
    {
        const Vector3f forward = camera_forward.GetSafetyNormalize();
        std::stable_sort(items.begin(), items.end(), [&](const SceneDrawItem &lhs, const SceneDrawItem &rhs)
        {
            const float lhs_depth = SectionDepth(lhs, camera_position, forward);
            const float rhs_depth = SectionDepth(rhs, camera_position, forward);
            if (lhs_depth != rhs_depth)
            {
                return lhs_depth < rhs_depth;
            }
            return IsLessOpaqueBatchKey(lhs, rhs);
        });
    }

    void SceneDrawListBuilder::SortAlphaBackToFront(
        std::vector<SceneDrawItem> &items, const Vector3f &camera_position,
        const Vector3f &camera_forward)
    {
        const Vector3f forward = camera_forward.GetSafetyNormalize();
        std::stable_sort(items.begin(), items.end(), [&](const SceneDrawItem &lhs, const SceneDrawItem &rhs)
        {
            return SectionDepth(lhs, camera_position, forward) > SectionDepth(rhs, camera_position, forward);
        });
    }
}
