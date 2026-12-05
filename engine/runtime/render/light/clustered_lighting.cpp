#include "render/light/clustered_lighting.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace kpengine::render
{
    namespace
    {
        bool Finite(const Vector4f &v)
        {
            return std::isfinite(v.x_) && std::isfinite(v.y_) &&
                   std::isfinite(v.z_) && std::isfinite(v.w_);
        }

        float SliceDepth(const ClusterLightingView &view, uint32_t slice, uint32_t count)
        {
            const float t = static_cast<float>(slice) / static_cast<float>(count);
            return view.orthographic ? view.near_depth + (view.far_depth - view.near_depth) * t
                : view.near_depth * std::pow(view.far_depth / view.near_depth, t);
        }

        struct CellBounds
        {
            Vector3f minimum{std::numeric_limits<float>::max()};
            Vector3f maximum{-std::numeric_limits<float>::max()};
        };

        bool Intersects(const CellBounds &cell, const Vector3f &center, float radius)
        {
            const float conservative_radius = radius + 1e-4f * std::max(1.0f, radius);
            float distance_squared = 0.0f;
            // Most cells are outside a finite light's depth interval.
            for (const size_t axis : {2u, 0u, 1u})
            {
                const float delta = center[axis] - std::clamp(center[axis], cell.minimum[axis], cell.maximum[axis]);
                if (std::abs(delta) > conservative_radius) return false;
                distance_squared += delta * delta;
            }
            return distance_squared <= conservative_radius * conservative_radius;
        }
    }

    ClusterLightingData BuildClusteredLighting(std::span<const LightGpuData> lights,
        const ClusterLightingView &view, const ClusterLightingSettings &settings)
    {
        ClusterLightingData result;
        result.header.identity[1] = static_cast<uint32_t>(std::min(lights.size(), size_t{kClusterMaxLights}));
        result.header.view = view.view.Transpose();
        result.header.view_projection = (view.projection * view.view).Transpose();
        const bool valid = settings.enabled && view.width != 0 && view.height != 0 &&
            settings.tile_size >= 16 && settings.tile_size <= 256 &&
            settings.depth_slices >= 1 && settings.depth_slices <= 32 &&
            settings.max_lights_per_cluster <= kClusterMaxLights &&
            settings.max_indices <= 1024 * 1024 && std::isfinite(view.near_depth) &&
            std::isfinite(view.far_depth) && view.near_depth > 0 && view.far_depth > view.near_depth;
        if (!valid) return result;
        const uint32_t nx = (view.width - 1) / settings.tile_size + 1;
        const uint32_t ny = (view.height - 1) / settings.tile_size + 1;
        const uint64_t cell_count = uint64_t{nx} * ny * settings.depth_slices;
        if (cell_count > 32768) return result;

        std::vector<uint32_t> local_lights;
        for (uint32_t i = 0; i < result.header.identity[1]; ++i)
        {
            if (!lights[i].enabled) continue;
            // A center-point sphere does not bound every rectangular-emitter sample.
            if (lights[i].type == static_cast<uint32_t>(LightGpuType::Directional) ||
                (lights[i].type == static_cast<uint32_t>(LightGpuType::Point) && lights[i].direction_inner_cone.w_ > .5f))
                result.words.push_back(i);
            else
            {
                if (!Finite(lights[i].position_range) || lights[i].position_range.w_ <= 0)
                    return ClusterLightingData{result.header};
                local_lights.push_back(i);
            }
        }
        // Small light sets avoid assignment; shader semantics and capacity stay identical.
        if (local_lights.size() <= 8) { result.words.clear(); return result; }
        result.header.grid = {nx, ny, settings.depth_slices, static_cast<uint32_t>(result.words.size())};
        const uint32_t headers_offset = static_cast<uint32_t>(result.words.size());
        result.words.resize(headers_offset + static_cast<size_t>(cell_count) * 2);
        const uint32_t indices_offset = static_cast<uint32_t>(result.words.size());
        result.header.offsets = {0, headers_offset, indices_offset, 0};
        result.header.depth = {view.near_depth, view.far_depth,
            1.0f / std::log(view.far_depth / view.near_depth), view.orthographic ? 1.0f : 0.0f};
        const float determinant = view.projection.Determinant();
        if (!std::isfinite(determinant) || std::abs(determinant) < 1e-12f)
            return ClusterLightingData{result.header};
        const Matrix4f inverse_projection = view.projection.Inverse();
        struct ViewRay { std::array<float, 3> origin{}, step{}; };
        std::vector<ViewRay> rays(static_cast<size_t>(nx + 1) * (ny + 1));
        for (uint32_t y = 0; y <= ny; ++y)
        for (uint32_t x = 0; x <= nx; ++x)
        {
            const float ndc_x = 2.0f * static_cast<float>(x) / nx - 1.0f;
            const float ndc_y = 2.0f * static_cast<float>(y) / ny - 1.0f;
            auto a = inverse_projection * Vector4f{ndc_x, ndc_y, -1.0f, 1.0f};
            auto b = inverse_projection * Vector4f{ndc_x, ndc_y, 1.0f, 1.0f};
            if (!Finite(a) || !Finite(b) || std::abs(a.w_) < 1e-8f || std::abs(b.w_) < 1e-8f)
                return ClusterLightingData{result.header};
            a = a / a.w_; b = b / b.w_;
            const float dz = b.z_ - a.z_;
            if (std::abs(dz) < 1e-8f) return ClusterLightingData{result.header};
            auto &ray = rays[static_cast<size_t>(y) * (nx + 1) + x];
            for (size_t axis = 0; axis < 3; ++axis)
            {
                ray.step[axis] = -(b[axis] - a[axis]) / dz;
                ray.origin[axis] = a[axis] + ray.step[axis] * a.z_;
            }
        }
        std::vector<float> slice_depths(settings.depth_slices + 1);
        for (uint32_t z = 0; z <= settings.depth_slices; ++z)
            slice_depths[z] = SliceDepth(view, z, settings.depth_slices);
        std::vector<Vector3f> centers(result.header.identity[1]);
        for (const uint32_t i : local_lights)
        {
            const Vector4f center = view.view * Vector4f{
                lights[i].position_range.x_, lights[i].position_range.y_, lights[i].position_range.z_, 1.0f};
            if (!Finite(center)) return ClusterLightingData{result.header};
            centers[i] = {center.x_, center.y_, center.z_};
        }
        std::vector<std::vector<uint32_t>> slice_lights(settings.depth_slices);
        for (uint32_t z = 0; z < settings.depth_slices; ++z)
            for (const uint32_t i : local_lights)
            {
                const float depth = -centers[i].z_;
                const float radius = lights[i].position_range.w_;
                const float margin = 1e-4f * std::max(1.0f, radius) +
                    1e-5f * std::max(1.0f, slice_depths[z + 1]);
                if (depth + radius + margin >= slice_depths[z] &&
                    depth - radius - margin <= slice_depths[z + 1])
                    slice_lights[z].push_back(i);
            }
        std::vector<uint32_t> counts;
        counts.reserve(static_cast<size_t>(cell_count));
        std::vector<uint32_t> candidates;
        candidates.reserve(local_lights.size());
        for (uint32_t z = 0; z < settings.depth_slices; ++z)
        for (uint32_t y = 0; y < ny; ++y)
        for (uint32_t x = 0; x < nx; ++x)
        {
            CellBounds bounds;
            for (uint32_t corner_y = 0; corner_y < 2; ++corner_y)
            for (uint32_t corner_x = 0; corner_x < 2; ++corner_x)
            {
                const auto &ray = rays[static_cast<size_t>(y + corner_y) * (nx + 1) + x + corner_x];
                for (uint32_t corner_z = 0; corner_z < 2; ++corner_z)
                    for (size_t axis = 0; axis < 3; ++axis)
                    {
                        const float point = ray.origin[axis] + ray.step[axis] * slice_depths[z + corner_z];
                        if (!std::isfinite(point)) return ClusterLightingData{result.header};
                        bounds.minimum[axis] = std::min(bounds.minimum[axis], point);
                        bounds.maximum[axis] = std::max(bounds.maximum[axis], point);
                    }
            }
            candidates.clear();
            for (const uint32_t i : slice_lights[z])
                if (Intersects(bounds, centers[i], lights[i].position_range.w_)) candidates.push_back(i);
            const uint32_t count = static_cast<uint32_t>(candidates.size());
            counts.push_back(count);
            result.max_list = std::max(result.max_list, count);
            result.mean_list += count;
            const size_t header = headers_offset + static_cast<size_t>((z * ny + y) * nx + x) * 2;
            result.words[header] = static_cast<uint32_t>(result.words.size());
            if (count > settings.max_lights_per_cluster ||
                count > settings.max_indices - (result.words.size() - indices_offset))
            {
                result.words[header + 1] = kClusterFallback;
                ++result.overflowed_clusters;
            }
            else
            {
                result.words[header + 1] = count;
                result.words.insert(result.words.end(), candidates.begin(), candidates.end());
            }
        }
        std::sort(counts.begin(), counts.end());
        result.mean_list /= static_cast<double>(cell_count);
        result.p95_list = counts[(counts.size() - 1) * 95 / 100];
        result.header.offsets[3] = static_cast<uint32_t>(result.words.size());
        result.header.identity[3] = 1;
        return result;
    }

    const ClusterLightingData &ClusteredLighting::Prepare(std::span<const LightGpuData> lights,
        const ClusterLightingView &view, const ClusterLightingSettings &settings)
    {
        reused_ = initialized_ && settings == settings_ && view.width == view_.width &&
            view.height == view_.height && view.near_depth == view_.near_depth &&
            view.far_depth == view_.far_depth && view.orthographic == view_.orthographic &&
            std::memcmp(&view.view, &view_.view, sizeof(Matrix4f)) == 0 &&
            std::memcmp(&view.projection, &view_.projection, sizeof(Matrix4f)) == 0 &&
            lights.size() == lights_.size() &&
            (lights.empty() || std::memcmp(lights.data(), lights_.data(), lights.size_bytes()) == 0);
        if (!reused_)
        {
            data_ = BuildClusteredLighting(lights, view, settings);
            payload_ = data_.Pack(lights);
            lights_.assign(lights.begin(), lights.end());
            view_ = view;
            settings_ = settings;
            initialized_ = true;
        }
        return data_;
    }

    std::vector<std::byte> ClusterLightingData::Pack(std::span<const LightGpuData> lights) const
    {
        std::vector<std::byte> bytes(kClusterStoragePrefix + words.size() * sizeof(uint32_t));
        std::memcpy(bytes.data(), &header, sizeof(header));
        const size_t count = std::min(lights.size(), size_t{kClusterMaxLights});
        if (count) std::memcpy(bytes.data() + sizeof(header), lights.data(), count * sizeof(LightGpuData));
        if (!words.empty()) std::memcpy(bytes.data() + kClusterStoragePrefix, words.data(), words.size() * sizeof(uint32_t));
        return bytes;
    }

    std::optional<std::span<const uint32_t>> ClusterLightingData::LocalCandidates(uint32_t cluster) const
    {
        const size_t header_word = header.offsets[1] + static_cast<size_t>(cluster) * 2;
        if (!header.identity[3] || header_word + 1 >= header.offsets[2]) return std::nullopt;
        const uint32_t offset = words[header_word], count = words[header_word + 1];
        if (count == kClusterFallback || offset > words.size() || count > words.size() - offset)
            return std::nullopt;
        return std::span<const uint32_t>(words).subspan(offset, count);
    }

    std::optional<uint32_t> FindLightingCluster(const ClusterLightingData &data, const Vector3f &position)
    {
        const auto &h = data.header;
        if (!h.identity[3]) return std::nullopt;
        const Vector4f world{position, 1.0f};
        const float depth = -(h.view.Transpose() * world).z_;
        const Vector4f clip = h.view_projection.Transpose() * world;
        if (!Finite(clip) || clip.w_ <= 0 || depth < h.depth.x_ || depth >= h.depth.y_) return std::nullopt;
        const float x = clip.x_ / clip.w_ * 0.5f + 0.5f, y = clip.y_ / clip.w_ * 0.5f + 0.5f;
        if (x < 0 || x >= 1 || y < 0 || y >= 1) return std::nullopt;
        const float t = h.depth.w_ > 0.5f ? (depth - h.depth.x_) / (h.depth.y_ - h.depth.x_)
            : std::log(depth / h.depth.x_) * h.depth.z_;
        const uint32_t z = std::min(static_cast<uint32_t>(std::max(t, 0.0f) * h.grid[2]), h.grid[2] - 1);
        return (z * h.grid[1] + static_cast<uint32_t>(y * h.grid[1])) * h.grid[0] + static_cast<uint32_t>(x * h.grid[0]);
    }
}
