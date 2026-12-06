#include "cluster_geometry.h"

#include <algorithm>
#include <cmath>
#include <cfloat>
#include <functional>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <tuple>

#include <meshoptimizer.h>
#define CLUSTERLOD_IMPLEMENTATION
#include <clusterlod.h>

namespace kpengine::resource
{
    namespace
    {
        void Require(bool value, const char *message)
        {
            if (!value) throw std::runtime_error(message);
        }
        uint32_t Narrow(size_t value)
        {
            Require(value <= UINT32_MAX, "cluster table exceeds 32-bit identity space"); return uint32_t(value);
        }
        float Outward(double value)
        {
            const float result = std::nextafter(static_cast<float>(value), std::numeric_limits<float>::infinity());
            Require(std::isfinite(result), "cluster bounds exceed finite float range"); return result;
        }
        void Expand(ClusterSphere &a, const ClusterSphere &b)
        {
            double distance = 0;
            for (size_t k = 0; k < 3; ++k) distance += std::pow(double(a.center[k]) - b.center[k], 2);
            a.radius = Outward(std::max(double(a.radius), std::sqrt(distance) + b.radius));
        }
        ClusterSphere Copy(clodBounds bounds)
        {
            return {{bounds.center[0], bounds.center[1], bounds.center[2]}, Outward(bounds.radius)};
        }
        std::vector<unsigned char> SourceLocks(const data::MeshData &mesh)
        {
            std::vector<unsigned char> locks(mesh.vertices.size());
            std::vector<uint32_t> order(mesh.vertices.size()); std::iota(order.begin(), order.end(), 0u);
            const auto position = [&](uint32_t i) {
                const auto &p = mesh.vertices[i].position; return std::tuple{p.x_, p.y_, p.z_};
            };
            std::sort(order.begin(), order.end(), [&](auto a, auto b) { return position(a) < position(b); });
            for (size_t i = 1; i < order.size(); ++i)
                if (position(order[i - 1]) == position(order[i]))
                    locks[order[i - 1]] = locks[order[i]] = meshopt_SimplifyVertex_Lock;
            return locks;
        }
        void SectionLocks(const data::MeshData &mesh, const data::MeshSection &section,
                          std::vector<unsigned char> &locks)
        {
            std::vector<uint64_t> edges; edges.reserve(section.index_count);
            for (uint32_t at = section.index_start; at < section.index_start + section.index_count; at += 3)
            {
                const auto *t = mesh.indices.data() + at;
                if (t[0] == t[1] || t[1] == t[2] || t[2] == t[0])
                    locks[t[0]] = locks[t[1]] = locks[t[2]] = meshopt_SimplifyVertex_Lock;
                for (size_t k = 0; k < 3; ++k)
                {
                    const auto a = std::min(t[k], t[(k + 1) % 3]), b = std::max(t[k], t[(k + 1) % 3]);
                    edges.push_back((uint64_t(a) << 32) | b);
                }
            }
            std::sort(edges.begin(), edges.end());
            for (size_t first = 0; first < edges.size();)
            {
                size_t end = first + 1;
                while (end < edges.size() && edges[end] == edges[first]) ++end;
                if (end - first != 2)
                {
                    locks[uint32_t(edges[first] >> 32)] = meshopt_SimplifyVertex_Lock;
                    locks[uint32_t(edges[first])] = meshopt_SimplifyVertex_Lock;
                }
                first = end;
            }
        }
        void BuildSearchForest(ClusterProduct &p, ClusterSection &section)
        {
            uint32_t levels = 0;
            for (size_t i = section.first_group; i < p.groups.size(); ++i) levels = std::max(levels, p.groups[i].level + 1);
            section.first_root = Narrow(p.roots.size()); section.root_count = levels;
            std::function<void(uint32_t, std::span<uint32_t>, uint32_t)> build;
            build = [&](uint32_t id, std::span<uint32_t> groups, uint32_t depth)
            {
                Require(depth <= 32, "cluster search forest exceeds depth policy");
                ClusterSearchNode node;
                node.bounds = p.groups[groups.front()].bounds;
                for (auto group : groups)
                {
                    const auto &g = p.groups[group]; Expand(node.bounds, g.bounds);
                    node.flags |= g.flags; node.error = std::max(node.error, g.error);
                }
                if (groups.size() == 1) node.group = groups.front();
                else
                {
                    std::array<float, 3> lo = node.bounds.center, hi = lo;
                    for (auto group : groups) for (size_t k = 0; k < 3; ++k)
                    {
                        lo[k] = std::min(lo[k], p.groups[group].bounds.center[k]);
                        hi[k] = std::max(hi[k], p.groups[group].bounds.center[k]);
                    }
                    size_t axis = 0;
                    for (size_t k = 1; k < 3; ++k) if (hi[k] - lo[k] > hi[axis] - lo[axis]) axis = k;
                    std::sort(groups.begin(), groups.end(), [&](uint32_t a, uint32_t b) {
                        return std::pair{p.groups[a].bounds.center[axis], a} < std::pair{p.groups[b].bounds.center[axis], b};
                    });
                    node.first_child = Narrow(p.nodes.size()); node.child_count = 2;
                    p.nodes.resize(p.nodes.size() + 2);
                    const size_t middle = groups.size() / 2;
                    build(node.first_child, groups.first(middle), depth + 1);
                    build(node.first_child + 1, groups.subspan(middle), depth + 1);
                    node.bounds = p.nodes[node.first_child].bounds;
                    Expand(node.bounds, p.nodes[node.first_child + 1].bounds);
                }
                p.nodes[id] = node;
            };
            for (uint32_t level = 0; level < levels; ++level)
            {
                std::vector<uint32_t> groups;
                for (uint32_t i = section.first_group; i < p.groups.size(); ++i)
                    if (p.groups[i].level == level) groups.push_back(i);
                Require(!groups.empty(), "missing cluster DAG level");
                const auto root = Narrow(p.nodes.size()); p.nodes.emplace_back(); p.roots.push_back(root);
                build(root, groups, 1);
            }
        }
    }

    ClusterProduct CookClusterGeometry(const data::MeshData &mesh, const ClusterCookSettings &settings,
                                      asset::ContentHash source)
    {
        ClusterProduct p;
        p.settings_hash = ClusterSettingsHash(settings); p.dependency_hash = ClusterDependencyHash();
        Require(uint64_t(mesh.vertices.size()) * 56 + uint64_t(mesh.indices.size()) * 4 <= settings.max_product_bytes,
                "source geometry exceeds cluster product policy");
        Require(mesh.indices.size() % 3 == 0, "source is not a triangle list");
        for (const auto &v : mesh.vertices)
        {
            const std::array<float, 14> f{v.position.x_, v.position.y_, v.position.z_, v.normal.x_, v.normal.y_, v.normal.z_,
                v.tex_coord.x_, v.tex_coord.y_, v.tangent.x_, v.tangent.y_, v.tangent.z_,
                v.bitangent.x_, v.bitangent.y_, v.bitangent.z_};
            for (auto value : f) Require(std::isfinite(value), "nonfinite source attribute");
        }
        for (auto i : mesh.indices) Require(i < mesh.vertices.size(), "source index out of range");
        uint64_t cursor = 0;
        for (const auto &s : mesh.sections)
        {
            Require(s.index_start == cursor && s.index_count % 3 == 0, "overlapping/uncovered/non-triangular source sections");
            cursor += s.index_count; Require(cursor <= mesh.indices.size(), "source section out of range");
            if (!mesh.materials.empty()) Require(s.material_index < mesh.materials.size() &&
                !mesh.materials[s.material_index].alpha_blended, "unsupported source material");
        }
        Require(cursor == mesh.indices.size(), "source indices have no owning section");
        p.source_hash = source == asset::ContentHash{} ? ClusterSourceHash(mesh) : source;
        p.vertices = mesh.vertices;
        auto source_locks = SourceLocks(mesh);
        for (size_t section_id = 0; section_id < mesh.sections.size(); ++section_id)
        {
            const auto &input_section = mesh.sections[section_id];
            ClusterSection section;
            section.source_section = Narrow(section_id); section.material = input_section.material_index;
            section.first_cluster = Narrow(p.clusters.size()); section.first_group = Narrow(p.groups.size());
            section.rescue_first_index = Narrow(p.indices.size()); section.rescue_index_count = input_section.index_count;
            if (input_section.index_count)
            {
                auto locks = source_locks; SectionLocks(mesh, input_section, locks);
                const auto &first = mesh.vertices[mesh.indices[input_section.index_start]].position;
                section.minimum = section.maximum = {first.x_, first.y_, first.z_};
                for (uint32_t j = 0; j < input_section.index_count; ++j)
                {
                    const auto &v = mesh.vertices[mesh.indices[input_section.index_start + j]].position;
                    const std::array<float, 3> pos{v.x_, v.y_, v.z_};
                    for (size_t k = 0; k < 3; ++k) { section.minimum[k] = std::min(section.minimum[k], pos[k]); section.maximum[k] = std::max(section.maximum[k], pos[k]); }
                }
                static_assert(sizeof(data::Vertex) == 56 && offsetof(data::Vertex, normal) == 12 && offsetof(data::Vertex, tex_coord) == 24);
                clodMesh input{};
                input.indices = mesh.indices.data() + input_section.index_start; input.index_count = input_section.index_count;
                input.vertex_count = mesh.vertices.size(); input.vertex_positions = &mesh.vertices.front().position.x_;
                input.vertex_positions_stride = sizeof(data::Vertex); input.vertex_attributes = &mesh.vertices.front().normal.x_;
                input.vertex_attributes_stride = sizeof(data::Vertex); input.vertex_lock = locks.data();
                const std::array<float, 11> weights{1, 1, 1, 1, 1, .1f, .1f, .1f, .1f, .1f, .1f};
                input.attribute_count = weights.size(); input.attribute_weights = weights.data();
                auto config = clodDefaultConfig(settings.max_triangles);
                config.max_vertices = settings.max_vertices; config.partition_size = settings.group_size;
                config.partition_sort = true; config.optimize_bounds = true;
                config.simplify_ratio = settings.simplify_ratio;
                config.simplify_permissive = config.simplify_fallback_permissive = config.simplify_fallback_sloppy = false;
                config.simplify_dilate_borders = false;
                clodBuild(config, input, [&](clodGroup raw, const clodCluster *clusters, size_t count) {
                    Require(raw.depth >= 0 && uint32_t(raw.depth) < settings.max_depth && count > 0,
                            "cluster group exceeds depth policy");
                    const uint32_t id = Narrow(p.groups.size());
                    ClusterGroup group;
                    group.first_cluster = Narrow(p.clusters.size()); group.cluster_count = Narrow(count);
                    group.level = uint32_t(raw.depth); group.bounds = Copy(raw.simplified);
                    group.flags = raw.simplified.error == FLT_MAX ? kClusterTerminal : 0;
                    group.error = group.flags ? 0 : raw.simplified.error;
                    for (size_t j = 0; j < count; ++j)
                    {
                        const auto &c = clusters[j];
                        Require(c.index_count > 0 && c.index_count <= settings.max_triangles * 3 && c.vertex_count <= settings.max_vertices,
                                "adapter cluster exceeds configured limits");
                        ClusterRecord output;
                        output.first_index = Narrow(p.indices.size()); output.index_count = Narrow(c.index_count);
                        output.group = id; output.refined_group = c.refined < 0 ? kClusterInvalid : uint32_t(c.refined);
                        output.section = Narrow(section_id); output.material = section.material; output.vertex_count = Narrow(c.vertex_count);
                        output.bounds = Copy(c.bounds);
                        double radius=output.bounds.radius;
                        for(size_t k=0;k<c.index_count;++k)
                        {
                            double distance2=0;
                            for(size_t axis=0;axis<3;++axis)
                                distance2+=std::pow(double(mesh.vertices[c.indices[k]].position[axis])-output.bounds.center[axis],2);
                            radius=std::max(radius,std::sqrt(distance2));
                        }
                        output.bounds.radius=Outward(radius);
                        Expand(group.bounds, output.bounds);
                        if (output.refined_group != kClusterInvalid)
                        {
                            Require(output.refined_group >= section.first_group && output.refined_group < id, "invalid adapter generating group");
                            const auto &refined = p.groups[output.refined_group];
                            Expand(group.bounds, refined.bounds); group.error = std::max(group.error, refined.error);
                        }
                        p.indices.insert(p.indices.end(), c.indices, c.indices + c.index_count);
                        p.clusters.push_back(output);
                    }
                    p.groups.push_back(group);
                    Require(ClusterProductByteCount(p) <= settings.max_product_bytes, "cluster hierarchy exceeds product budget");
                    return static_cast<int>(id);
                });
            }
            section.cluster_count = Narrow(p.clusters.size()) - section.first_cluster;
            section.group_count = Narrow(p.groups.size()) - section.first_group;
            std::vector<bool> replaced(section.group_count);
            for (uint32_t i = section.first_cluster; i < p.clusters.size(); ++i)
                if (p.clusters[i].refined_group != kClusterInvalid) replaced[p.clusters[i].refined_group - section.first_group] = true;
            for (uint32_t i = section.first_group; i < p.groups.size(); ++i)
                if (!replaced[i - section.first_group]) p.groups[i].flags |= kClusterTerminal;
            BuildSearchForest(p, section); p.sections.push_back(section);
            Require(ClusterProductByteCount(p) <= settings.max_product_bytes, "cluster search forest exceeds product budget");
        }
        ValidateClusterProduct(p, &mesh); return p;
    }
}
