#include "cluster_geometry.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

namespace kpengine::resource
{
    namespace
    {
        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
        constexpr std::array<uint64_t, 7> kStrides{56, 4, 64, 48, 48, 64, 4};
        void Require(bool value, const char *message)
        {
            if (!value) throw std::runtime_error(message);
        }
        uint64_t Align(uint64_t value, uint64_t alignment = 16)
        {
            return (value + alignment - 1) & ~(alignment - 1);
        }
        std::array<float, 14> Floats(const data::Vertex &v)
        {
            return {v.position.x_, v.position.y_, v.position.z_, v.normal.x_, v.normal.y_, v.normal.z_,
                    v.tex_coord.x_, v.tex_coord.y_, v.tangent.x_, v.tangent.y_, v.tangent.z_,
                    v.bitangent.x_, v.bitangent.y_, v.bitangent.z_};
        }
        struct Writer
        {
            std::vector<std::byte> bytes;
            void U32(uint32_t value) { for (unsigned n = 0; n < 4; ++n) bytes.push_back(std::byte(value >> (n * 8))); }
            void U64(uint64_t value) { U32(uint32_t(value)); U32(uint32_t(value >> 32)); }
            void F(float value) { U32(std::bit_cast<uint32_t>(value)); }
            void Hash(asset::ContentHash h) { for (auto b : h.bytes) bytes.push_back(std::byte(b)); }
            void Sphere(const ClusterSphere &s) { for (auto f : s.center) F(f); F(s.radius); }
            void Pad(uint64_t size) { bytes.resize(static_cast<size_t>(size)); }
        };
        struct Reader
        {
            std::span<const std::byte> bytes;
            size_t at = 0;
            uint32_t U32()
            {
                Require(at <= bytes.size() && bytes.size() - at >= 4, "truncated cluster product");
                uint32_t value = 0;
                for (unsigned n = 0; n < 4; ++n) value |= uint32_t(bytes[at++]) << (n * 8);
                return value;
            }
            uint64_t U64() { const uint64_t lo = U32(); return lo | (uint64_t(U32()) << 32); }
            float F() { return std::bit_cast<float>(U32()); }
            asset::ContentHash Hash()
            {
                asset::ContentHash h;
                for (auto &b : h.bytes) { Require(at < bytes.size(), "truncated hash"); b = uint8_t(bytes[at++]); }
                return h;
            }
            ClusterSphere Sphere()
            {
                ClusterSphere s;
                for (auto &f : s.center) f = F();
                s.radius = F(); return s;
            }
            void Zero(size_t count) { while (count--) { Require(at < bytes.size() && bytes[at++] == std::byte{0}, "nonzero reserved product bytes"); } }
        };
        std::array<uint32_t, 7> Counts(const ClusterProduct &p)
        {
            const std::array<size_t, 7> counts{p.vertices.size(), p.indices.size(), p.clusters.size(),
                p.groups.size(), p.nodes.size(), p.sections.size(), p.roots.size()};
            std::array<uint32_t, 7> result{};
            for (size_t i = 0; i < counts.size(); ++i)
            {
                Require(counts[i] <= UINT32_MAX, "cluster table count overflow"); result[i] = uint32_t(counts[i]);
            }
            return result;
        }
        std::array<uint64_t, 7> Offsets(const std::array<uint32_t, 7> &counts)
        {
            std::array<uint64_t, 7> result{};
            uint64_t offset = 256;
            for (size_t i = 0; i < result.size(); ++i)
            {
                offset = Align(offset, i == 6 ? 4 : 16); result[i] = offset;
                offset += uint64_t(counts[i]) * kStrides[i];
            }
            Require(offset <= kClusterProductMaxBytes, "cluster product exceeds 512 MiB policy");
            return result;
        }
        bool Contains(const ClusterSphere &parent, const ClusterSphere &child)
        {
            double distance = 0;
            for (size_t i = 0; i < 3; ++i) distance += std::pow(double(parent.center[i]) - child.center[i], 2);
            return std::sqrt(distance) + child.radius <= parent.radius + 1e-4 * std::max(1.f, parent.radius);
        }
        void ValidateBounds(const ClusterSphere &s, float error = 0)
        {
            for (float f : s.center) Require(std::isfinite(f), "nonfinite cluster sphere");
            Require(std::isfinite(s.radius) && s.radius >= 0 && std::isfinite(error) && error >= 0,
                    "invalid cluster sphere/error");
        }
        using Triangle = std::array<uint32_t, 3>;
        std::vector<Triangle> Triangles(std::span<const uint32_t> indices)
        {
            std::vector<Triangle> result; result.reserve(indices.size() / 3);
            for (size_t i = 0; i < indices.size(); i += 3)
            {
                Triangle t{indices[i], indices[i + 1], indices[i + 2]};
                const auto pivot = std::min_element(t.begin(), t.end());
                std::rotate(t.begin(), pivot, t.end()); result.push_back(t);
            }
            std::sort(result.begin(), result.end()); return result;
        }
    }

    asset::ContentHash ClusterSettingsHash(const ClusterCookSettings &s)
    {
        Require(s.max_triangles >= 4 && s.max_triangles <= 128 && s.max_vertices >= 3 && s.max_vertices <= 128 &&
                s.group_size >= 2 && s.group_size <= 32 && s.max_depth > 0 && s.max_depth <= 32 &&
                std::isfinite(s.simplify_ratio) && s.simplify_ratio > 0 && s.simplify_ratio < 1 &&
                s.max_product_bytes >= 256 && s.max_product_bytes <= kClusterProductMaxBytes,
                "unsupported cluster cook settings");
        Writer w; w.U32(s.max_triangles); w.U32(s.max_vertices); w.U32(s.group_size); w.U32(s.max_depth);
        w.F(s.simplify_ratio); w.U64(s.max_product_bytes); return asset::Sha256(w.bytes);
    }
    asset::ContentHash ClusterDependencyHash()
    {
        return asset::Sha256("meshoptimizer:a225a5772c29aef9fc8c182791dcaba048817cf9;kp-strict-adapter-v4");
    }
    asset::ContentHash ClusterCacheKey(asset::ContentHash source, const ClusterCookSettings &settings)
    {
        return asset::Sha256(source.ToHex() + ClusterSettingsHash(settings).ToHex() + ClusterDependencyHash().ToHex());
    }
    asset::ContentHash ClusterSourceHash(const data::MeshData &mesh)
    {
        Writer w;
        Require(mesh.vertices.size() <= UINT32_MAX && mesh.indices.size() <= UINT32_MAX && mesh.sections.size() <= UINT32_MAX,
                "source geometry count overflow");
        w.U32(uint32_t(mesh.vertices.size())); w.U32(uint32_t(mesh.indices.size())); w.U32(uint32_t(mesh.sections.size()));
        for (const auto &v : mesh.vertices) for (float f : Floats(v)) w.F(f);
        for (auto i : mesh.indices) w.U32(i);
        for (const auto &s : mesh.sections) { w.U32(s.index_start); w.U32(s.index_count); w.U32(s.material_index); }
        Require(mesh.materials.size() <= UINT32_MAX, "source material count overflow");
        w.U32(uint32_t(mesh.materials.size()));
        for (const auto &material : mesh.materials) w.U32(material.alpha_blended ? 1u : 0u);
        return asset::Sha256(w.bytes);
    }
    uint64_t ClusterProductByteCount(const ClusterProduct &p)
    {
        const auto c = Counts(p); const auto o = Offsets(c); return o.back() + uint64_t(c.back()) * 4;
    }
    void ValidateClusterProduct(const ClusterProduct &p, const data::MeshData *source)
    {
        (void)ClusterProductByteCount(p);
        Require(p.dependency_hash == ClusterDependencyHash(), "cluster dependency revision mismatch");
        for (const auto &v : p.vertices) for (float f : Floats(v)) Require(std::isfinite(f), "nonfinite cluster vertex");
        for (auto i : p.indices) Require(i < p.vertices.size(), "cluster vertex index out of range");
        std::vector<uint32_t> references(p.groups.size());
        uint64_t index_end = 0;
        for (size_t i = 0; i < p.clusters.size(); ++i)
        {
            const auto &c = p.clusters[i]; ValidateBounds(c.bounds);
            Require(c.group < p.groups.size() && c.section < p.sections.size() && c.flags == 0 &&
                    c.first_index == index_end && c.index_count > 0 && c.index_count % 3 == 0 && c.index_count <= 384 &&
                    c.vertex_count >= 1 && c.vertex_count <= 128, "invalid cluster record");
            index_end += c.index_count; Require(index_end <= p.indices.size(), "cluster index range escapes table");
            const auto &g = p.groups[c.group];
            Require(i >= g.first_cluster && i - g.first_cluster < g.cluster_count && Contains(g.bounds, c.bounds),
                    "cluster/group ownership or bounds mismatch");
            std::array<uint32_t, 384> unique{};
            std::copy_n(p.indices.begin() + c.first_index, c.index_count, unique.begin());
            std::sort(unique.begin(), unique.begin() + c.index_count);
            Require(size_t(std::unique(unique.begin(), unique.begin() + c.index_count) - unique.begin()) == c.vertex_count,
                    "cluster unique vertex count mismatch");
            for (uint32_t j = 0; j < c.index_count; ++j)
            {
                const auto &v = p.vertices[p.indices[c.first_index + j]].position;
                Require(Contains(c.bounds, {{v.x_, v.y_, v.z_}, 0}), "cluster sphere misses geometry");
                const auto &section = p.sections[c.section];
                const std::array<float, 3> point{v.x_, v.y_, v.z_};
                for (size_t axis = 0; axis < 3; ++axis)
                    Require(point[axis] >= section.minimum[axis] && point[axis] <= section.maximum[axis],
                            "section bounds miss cluster geometry");
            }
            if (c.refined_group != kClusterInvalid)
            {
                Require(c.refined_group < c.group, "cyclic or forward refined group");
                const auto &refined = p.groups[c.refined_group];
                Require(!(refined.flags & kClusterTerminal) && refined.level < g.level &&
                        Contains(g.bounds, refined.bounds) && g.error >= refined.error,
                        "nonmonotonic replacement bounds/error/level");
                ++references[c.refined_group];
            }
            else Require(g.level == 0, "non-original cluster missing generating group");
        }
        Require(index_end == p.indices.size(), "unowned cluster indices");
        uint64_t cluster_end = 0, group_end = 0, root_end = 0;
        std::vector<uint8_t> visited(p.nodes.size()), leaves(p.groups.size());
        for (size_t section_id = 0; section_id < p.sections.size(); ++section_id)
        {
            const auto &s = p.sections[section_id];
            Require(s.source_section == section_id && s.first_cluster == cluster_end && s.first_group == group_end &&
                    s.first_root == root_end, "noncanonical section ownership");
            cluster_end += s.cluster_count; group_end += s.group_count; root_end += s.root_count;
            Require(cluster_end <= p.clusters.size() && group_end <= p.groups.size() && root_end <= p.roots.size(),
                    "section ranges escape tables");
            for (size_t axis = 0; axis < 3; ++axis)
                Require(std::isfinite(s.minimum[axis]) && std::isfinite(s.maximum[axis]) && s.minimum[axis] <= s.maximum[axis],
                        "invalid section bounds");
            uint32_t level_count = 0; uint64_t original_count = 0;
            for (uint32_t i = s.first_group; i < group_end; ++i)
            {
                const auto &g = p.groups[i]; ValidateBounds(g.bounds, g.error);
                Require(g.first_cluster >= s.first_cluster && uint64_t(g.first_cluster) + g.cluster_count <= cluster_end &&
                        g.cluster_count && g.level < 32 && (g.flags & ~kClusterTerminal) == 0 &&
                        bool(g.flags & kClusterTerminal) == (references[i] == 0), "invalid group or terminal flag");
                if (i == s.first_group) Require(g.first_cluster == s.first_cluster, "group cluster range start mismatch");
                else Require(g.first_cluster == p.groups[i - 1].first_cluster + p.groups[i - 1].cluster_count,
                             "overlapping or missing group clusters");
                level_count = std::max(level_count, g.level + 1);
                for (uint32_t j = g.first_cluster; j < g.first_cluster + g.cluster_count; ++j)
                {
                    const auto &c = p.clusters[j];
                    Require(c.group == i && c.section == section_id && c.material == s.material, "cross-section cluster/group");
                    if (c.refined_group == kClusterInvalid)
                    {
                        Require(g.level == 0 && c.first_index == uint64_t(s.rescue_first_index) + original_count,
                                "noncontiguous full-detail rescue range");
                        original_count += c.index_count;
                    }
                    else Require(c.refined_group >= s.first_group, "cross-section replacement link");
                }
            }
            Require(level_count == s.root_count && original_count == s.rescue_index_count &&
                    uint64_t(s.rescue_first_index) + s.rescue_index_count <= p.indices.size(), "section rescue/root mismatch");
            if (s.group_count) Require(p.groups[group_end - 1].first_cluster + p.groups[group_end - 1].cluster_count == cluster_end,
                                      "unowned section clusters");
            else Require(s.cluster_count == 0 && s.rescue_index_count == 0, "empty section owns geometry");
            for (uint32_t level = 0; level < s.root_count; ++level)
            {
                std::vector<std::pair<uint32_t, uint32_t>> stack{{p.roots[s.first_root + level], 1}};
                while (!stack.empty())
                {
                    const auto [id, depth] = stack.back(); stack.pop_back();
                    Require(id < p.nodes.size() && depth <= 32 && !visited[id]++, "cyclic/shared/deep search node");
                    const auto &n = p.nodes[id]; ValidateBounds(n.bounds, n.error);
                    Require((n.flags & ~kClusterTerminal) == 0, "unknown search node flags");
                    if (n.group != kClusterInvalid)
                    {
                        Require(n.child_count == 0 && n.first_child == 0 && n.group >= s.first_group && n.group < group_end &&
                                !leaves[n.group]++, "invalid search leaf");
                        const auto &g = p.groups[n.group];
                        Require(g.level == level && n.flags == g.flags && Contains(n.bounds, g.bounds) && n.error >= g.error,
                                "search leaf/group metrics mismatch");
                    }
                    else
                    {
                        Require(n.child_count >= 2 && n.child_count <= 8 && n.first_child > id &&
                                uint64_t(n.first_child) + n.child_count <= p.nodes.size(), "invalid search children");
                        uint32_t flags = 0;
                        for (uint32_t j = n.first_child; j < n.first_child + n.child_count; ++j)
                        {
                            const auto &child = p.nodes[j]; flags |= child.flags;
                            Require(Contains(n.bounds, child.bounds) && n.error >= child.error, "nonmonotonic search bounds/error");
                            stack.emplace_back(j, depth + 1);
                        }
                        Require(n.flags == flags, "search terminal propagation mismatch");
                    }
                }
            }

        }
        Require(cluster_end == p.clusters.size() && group_end == p.groups.size() && root_end == p.roots.size() &&
                std::all_of(visited.begin(), visited.end(), [](auto v) { return v == 1; }) &&
                std::all_of(leaves.begin(), leaves.end(), [](auto v) { return v == 1; }), "unowned product records");
        if (source) ValidateClusterSourceCoverage(p, *source);
    }

    void ValidateClusterSourceCoverage(const ClusterProduct &p, const data::MeshData &source)
    {
        Require(p.vertices == source.vertices && p.sections.size() == source.sections.size(), "source vertices changed");
        for (size_t section_id = 0; section_id < p.sections.size(); ++section_id)
        {
            const auto &s = p.sections[section_id];
            const auto &original = source.sections[section_id];
            Require(original.material_index == s.material && original.index_count == s.rescue_index_count &&
                    uint64_t(original.index_start) + original.index_count <= source.indices.size() &&
                    uint64_t(s.rescue_first_index) + s.rescue_index_count <= p.indices.size(), "source section mismatch");
            Require(Triangles(std::span(p.indices).subspan(s.rescue_first_index, s.rescue_index_count)) ==
                    Triangles(std::span(source.indices).subspan(original.index_start, original.index_count)),
                    "full-detail triangle coverage/winding mismatch");
        }
    }

    std::vector<std::byte> SerializeClusterProduct(const ClusterProduct &p)
    {
        ValidateClusterProduct(p);
        const auto counts = Counts(p); const auto offsets = Offsets(counts);
        Writer w; w.bytes.reserve(size_t(ClusterProductByteCount(p)));
        for (char c : std::string_view("KPCGEO01")) w.bytes.push_back(std::byte(c));
        w.U32(1); w.U32(0); w.Hash(p.source_hash); w.Hash(p.settings_hash); w.Hash(p.dependency_hash); w.Pad(144);
        w.U32(1); w.U32(counts[5]); w.U32(counts[2]); w.U32(counts[3]); w.U32(counts[4]);
        w.U32(counts[6]); w.U32(counts[0]); w.U32(counts[1]);
        w.U64(ClusterProductByteCount(p) - 256); for (auto o : offsets) w.U64(o); w.Pad(256);
        w.Pad(offsets[0]); for (const auto &v : p.vertices) for (float f : Floats(v)) w.F(f);
        w.Pad(offsets[1]); for (auto i : p.indices) w.U32(i);
        w.Pad(offsets[2]); for (const auto &c : p.clusters)
        {
            const auto start = w.bytes.size();
            for (auto v : {c.first_index, c.index_count, c.group, c.refined_group, c.section, c.material, c.vertex_count, c.flags}) w.U32(v);
            w.Sphere(c.bounds); w.Pad(start + 64);
        }
        w.Pad(offsets[3]); for (const auto &g : p.groups)
        {
            const auto start = w.bytes.size();
            for (auto v : {g.first_cluster, g.cluster_count, g.level, g.flags}) w.U32(v);
            w.Sphere(g.bounds); w.F(g.error); w.Pad(start + 48);
        }
        w.Pad(offsets[4]); for (const auto &n : p.nodes)
        {
            const auto start = w.bytes.size();
            for (auto v : {n.first_child, n.child_count, n.group, n.flags}) w.U32(v);
            w.Sphere(n.bounds); w.F(n.error); w.Pad(start + 48);
        }
        w.Pad(offsets[5]); for (const auto &s : p.sections)
        {
            for (auto v : {s.source_section, s.material, s.first_cluster, s.cluster_count, s.first_group, s.group_count,
                          s.first_root, s.root_count, s.rescue_first_index, s.rescue_index_count}) w.U32(v);
            for (float f : s.minimum) w.F(f); for (float f : s.maximum) w.F(f);
        }
        w.Pad(offsets[6]); for (auto root : p.roots) w.U32(root);
        const auto hash = asset::Sha256(std::span<const std::byte>(w.bytes).subspan(256));
        for (size_t i = 0; i < 32; ++i) w.bytes[112 + i] = std::byte(hash.bytes[i]);
        return std::move(w.bytes);
    }

    ClusterProduct DeserializeClusterProduct(std::span<const std::byte> bytes)
    {
        Require(bytes.size() >= 256 && bytes.size() <= kClusterProductMaxBytes, "invalid cluster product length");
        Require(std::memcmp(bytes.data(), "KPCGEO01", 8) == 0, "invalid cluster magic");
        Reader r{bytes, 8}; Require(r.U32() == 1 && r.U32() == 0, "unknown cluster schema/flags");
        ClusterProduct p; p.source_hash = r.Hash(); p.settings_hash = r.Hash(); p.dependency_hash = r.Hash();
        const auto hash = r.Hash(); Require(r.U32() == 1, "unsupported cluster vertex layout");
        std::array<uint32_t, 7> c{};
        c[5] = r.U32(); c[2] = r.U32(); c[3] = r.U32(); c[4] = r.U32(); c[6] = r.U32(); c[0] = r.U32(); c[1] = r.U32();
        Require(r.U64() == bytes.size() - 256, "cluster payload length mismatch");
        const auto o = Offsets(c); for (auto offset : o) Require(r.U64() == offset, "noncanonical/overlapping cluster tables");
        r.Zero(16); Require(o.back() + uint64_t(c.back()) * 4 == bytes.size(), "cluster table lengths mismatch");
        Require(asset::Sha256(bytes.subspan(256)) == hash, "cluster payload SHA-256 mismatch");
        Require(p.dependency_hash == ClusterDependencyHash(), "cluster dependency mismatch");
        p.vertices.resize(c[0]); p.indices.resize(c[1]); p.clusters.resize(c[2]); p.groups.resize(c[3]);
        p.nodes.resize(c[4]); p.sections.resize(c[5]); p.roots.resize(c[6]);
        const auto table = [&](size_t i) { while (r.at < o[i]) r.Zero(1); Require(r.at == o[i], "cluster table overlap"); };
        table(0); for (auto &v : p.vertices)
        {
            std::array<float, 14> f{}; for (auto &value : f) value = r.F();
            v = {{f[0], f[1], f[2]}, {f[3], f[4], f[5]}, {f[6], f[7]}, {f[8], f[9], f[10]}, {f[11], f[12], f[13]}};
        }
        table(1); for (auto &i : p.indices) i = r.U32();
        table(2); for (auto &v : p.clusters)
        {
            v.first_index = r.U32(); v.index_count = r.U32(); v.group = r.U32(); v.refined_group = r.U32();
            v.section = r.U32(); v.material = r.U32(); v.vertex_count = r.U32(); v.flags = r.U32(); v.bounds = r.Sphere(); r.Zero(16);
        }
        table(3); for (auto &v : p.groups)
        {
            v.first_cluster = r.U32(); v.cluster_count = r.U32(); v.level = r.U32(); v.flags = r.U32();
            v.bounds = r.Sphere(); v.error = r.F(); r.Zero(12);
        }
        table(4); for (auto &v : p.nodes)
        {
            v.first_child = r.U32(); v.child_count = r.U32(); v.group = r.U32(); v.flags = r.U32();
            v.bounds = r.Sphere(); v.error = r.F(); r.Zero(12);
        }
        table(5); for (auto &v : p.sections)
        {
            v.source_section = r.U32(); v.material = r.U32(); v.first_cluster = r.U32(); v.cluster_count = r.U32();
            v.first_group = r.U32(); v.group_count = r.U32(); v.first_root = r.U32(); v.root_count = r.U32();
            v.rescue_first_index = r.U32(); v.rescue_index_count = r.U32();
            for (auto &f : v.minimum) f = r.F(); for (auto &f : v.maximum) f = r.F();
        }
        table(6); for (auto &v : p.roots) v = r.U32();
        ValidateClusterProduct(p); return p;
    }
}
