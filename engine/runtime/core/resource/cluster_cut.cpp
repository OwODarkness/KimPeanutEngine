#include "cluster_cut.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>
#include <tuple>

namespace kpengine::resource
{
    namespace
    {
        void CheckView(const ClusterCutView &v)
        {
            if (!(v.scale > 0 && v.height > 0 && v.projection_y > 0 && v.near_distance > 0 &&
                  v.threshold >= 0) ||
                !std::isfinite(v.scale + v.height + v.projection_y + v.near_distance + v.threshold))
                throw std::runtime_error("invalid cluster cut view");
            double length = 0;
            for (size_t k = 0; k < 3; ++k)
            {
                if (!std::isfinite(v.camera[k] + v.forward[k]))
                    throw std::runtime_error("invalid camera");
                length += v.forward[k] * v.forward[k];
            }
            if (std::abs(length - 1) > .0001)
                throw std::runtime_error("cut forward must be normalized");
            for (double x : v.object_to_world)
                if (!std::isfinite(x))
                    throw std::runtime_error("invalid cut transform");
            for (size_t a = 0; a < 3; ++a)
                for (size_t b = 0; b < 3; ++b)
                {
                    double dot = 0;
                    for (size_t r = 0; r < 3; ++r)
                        dot += v.object_to_world[r * 4 + a] * v.object_to_world[r * 4 + b];
                    if (std::abs(dot - (a == b ? v.scale * v.scale : 0)) > 1e-4 * v.scale * v.scale)
                        throw std::runtime_error("nonuniform/sheared cut transform");
                }
            const auto &m = v.object_to_world;
            const double det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) +
                               m[2] * (m[4] * m[9] - m[5] * m[8]);
            if (!(det > 0) || m[12] != 0 || m[13] != 0 || m[14] != 0 || m[15] != 1)
                throw std::runtime_error("unsupported cut transform");
        }
        bool Refine(const ClusterSphere &b, float error, uint32_t flags, const ClusterCutView &v)
        {
            return v.full_detail || (flags & kClusterTerminal) ||
                   ClusterProjectedError(b, error, v) > v.threshold;
        }
    } // namespace
    double ClusterProjectedError(const ClusterSphere &b, double error, const ClusterCutView &v)
    {
        double distance2 = 0, depth = 0;
        for (size_t row = 0; row < 3; ++row)
        {
            double x = v.object_to_world[row * 4 + 3] - v.camera[row];
            for (size_t col = 0; col < 3; ++col)
                x += v.object_to_world[row * 4 + col] * b.center[col];
            distance2 += x * x;
            depth += x * v.forward[row];
        }
        const double radius = b.radius * v.scale;
        if (depth - radius <= v.near_distance || std::sqrt(distance2) - radius <= v.near_distance)
            return std::numeric_limits<double>::infinity();
        return error * v.scale * (v.height * v.projection_y * .5) /
               (v.orthographic ? 1 : std::max(std::sqrt(distance2) - radius, v.near_distance));
    }
    std::vector<uint32_t> SelectClusterCutFlat(const ClusterProduct &p, const ClusterCutView &v)
    {
        CheckView(v);
        std::vector<bool> refine;
        refine.reserve(p.groups.size());
        for (const auto &g : p.groups)
            refine.push_back(Refine(g.bounds, g.error, g.flags, v));
        std::vector<uint32_t> cut;
        for (uint32_t i = 0; i < p.clusters.size(); ++i)
        {
            const auto &c = p.clusters[i];
            if (refine[c.group] && (c.refined_group == kClusterInvalid || !refine[c.refined_group]))
                cut.push_back(i);
        }
        return cut;
    }
    std::vector<uint32_t> SelectClusterCutBvh(const ClusterProduct &p, const ClusterCutView &v)
    {
        CheckView(v);
        std::vector<uint32_t> work = p.roots, cut;
        while (!work.empty())
        {
            const auto id = work.back();
            work.pop_back();
            const auto &n = p.nodes[id];
            if (!Refine(n.bounds, n.error, n.flags, v))
                continue;
            if (n.child_count)
                for (uint32_t k = 0; k < n.child_count; ++k)
                    work.push_back(n.first_child + k);
            else
            {
                const auto &g = p.groups[n.group];
                if (!Refine(g.bounds, g.error, g.flags, v))
                    continue;
                for (uint32_t i = g.first_cluster; i < g.first_cluster + g.cluster_count; ++i)
                {
                    const auto finer = p.clusters[i].refined_group;
                    if (finer == kClusterInvalid ||
                        !Refine(p.groups[finer].bounds, p.groups[finer].error, p.groups[finer].flags, v))
                        cut.push_back(i);
                }
            }
        }
        std::sort(cut.begin(), cut.end());
        return cut;
    }
    void ValidateClusterReplacementCoverage(const ClusterProduct &p, std::span<const uint32_t> cut)
    {
        std::vector<uint32_t> ownership(p.clusters.size()), order(p.groups.size());
        std::vector<std::vector<uint32_t>> generated(p.groups.size());
        for (uint32_t i = 0; i < p.clusters.size(); ++i)
            if (p.clusters[i].refined_group != kClusterInvalid)
                generated[p.clusters[i].refined_group].push_back(i);
        for (auto i : cut)
            if (i >= ownership.size() || ++ownership[i] != 1)
                throw std::runtime_error("invalid/duplicate cut cluster");
        for (uint32_t i = 0; i < order.size(); ++i)
            order[i] = i;
        std::sort(order.begin(), order.end(),
                  [&](auto a, auto b) { return p.groups[a].level > p.groups[b].level; });
        for (auto g : order)
        {
            const auto &replacement = generated[g];
            if (replacement.empty())
                continue;
            const auto count = ownership[replacement.front()];
            for (auto c : replacement)
                if (ownership[c] != count || count > 1)
                    throw std::runtime_error("partial or overlapping group replacement");
            if (count)
                for (uint32_t c = p.groups[g].first_cluster;
                     c < p.groups[g].first_cluster + p.groups[g].cluster_count; ++c)
                    if (++ownership[c] > 1)
                        throw std::runtime_error("overlapping cut ancestry");
        }
        for (uint32_t c = 0; c < p.clusters.size(); ++c)
            if (p.clusters[c].refined_group == kClusterInvalid && ownership[c] != 1)
                throw std::runtime_error("cut leaves source region uncovered");
    }
    std::vector<std::array<uint32_t, 8>> ClusterCutBoundary(const ClusterProduct &p,
                                                            std::span<const uint32_t> cut)
    {
        using Point = std::array<uint32_t, 3>;
        using Edge = std::tuple<uint32_t, uint32_t, Point, Point>;
        std::vector<uint32_t> component(p.vertices.size());
        std::iota(component.begin(), component.end(), 0u);
        const auto root = [&](uint32_t a)
        {
            while (component[a] != a)
            {
                component[a] = component[component[a]];
                a = component[a];
            }
            return a;
        };
        for (const auto &c : p.clusters)
            if (c.refined_group == kClusterInvalid)
                for (uint32_t i = c.first_index; i < c.first_index + c.index_count; i += 3)
                    for (uint32_t k = 1; k < 3; ++k)
                    {
                        auto a = root(p.indices[i]), b = root(p.indices[i + k]);
                        component[std::max(a, b)] = std::min(a, b);
                    }
        std::map<Edge, int64_t> edges;
        const auto point = [&](uint32_t i)
        {
            Point r{};
            for (size_t k = 0; k < 3; ++k)
            {
                float x = p.vertices[i].position[k];
                r[k] = std::bit_cast<uint32_t>(x == 0 ? 0.f : x);
            }
            return r;
        };
        for (auto c : cut)
            for (uint32_t i = p.clusters.at(c).first_index;
                 i < p.clusters[c].first_index + p.clusters[c].index_count; i += 3)
                for (uint32_t k = 0; k < 3; ++k)
                {
                    auto a = point(p.indices[i + k]), b = point(p.indices[i + (k + 1) % 3]);
                    if (a == b)
                        continue;
                    const auto sheet = root(p.indices[i + k]);
                    if (a < b)
                        ++edges[{p.clusters[c].section, sheet, a, b}];
                    else
                        --edges[{p.clusters[c].section, sheet, b, a}];
                }
        std::vector<std::array<uint32_t, 8>> result;
        for (auto [e, count] : edges)
            for (int64_t k = 0; k < std::abs(count); ++k)
            {
                const auto &[section, sheet, lo, hi] = e;
                const auto &a = count < 0 ? hi : lo, &b = count < 0 ? lo : hi;
                result.push_back({section, sheet, a[0], a[1], a[2], b[0], b[1], b[2]});
            }
        return result;
    }
} // namespace kpengine::resource
