#include "cluster_residency.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>
#include <stdexcept>

namespace kpengine::render
{
    namespace
    {
        uint64_t Align(uint64_t x)
        {
            if (x > UINT64_MAX - 255)
                throw std::runtime_error("cluster size overflow");
            return (x + 255) & ~255ull;
        }
        uint64_t Word64(std::span<const std::byte> b, size_t offset)
        {
            uint64_t r = 0;
            for (size_t k = 0; k < 8; ++k)
                r |= uint64_t(std::to_integer<uint8_t>(b[offset + k])) << (k * 8);
            return r;
        }
        uint64_t Scratch(const resource::ClusterProduct &p)
        {
            return Align(p.nodes.size() * 32ull) + Align(p.clusters.size() * 36ull) +
                   Align(p.sections.size() * 64ull) + Align(p.roots.size() * 16ull) + Align(192);
        }
        std::optional<resource::ClusterCutView> View(const MeshProxy &proxy, const RenderCamera &camera,
                                                     uint32_t height, double threshold, bool full)
        {
            const auto &s = proxy.world_transform.scale_;
            if (!(s[0] > 0) || !std::isfinite(s[0]) || std::abs(s[0] - s[1]) > 1e-6 ||
                std::abs(s[0] - s[2]) > 1e-6)
                return {};
            resource::ClusterCutView v;
            const auto m = Matrix4f::MakeTransformMatrix(proxy.world_transform);
            for (size_t r = 0; r < 4; ++r)
                for (size_t c = 0; c < 4; ++c)
                {
                    v.object_to_world[r * 4 + c] = m[r][c];
                    if (!std::isfinite(m[r][c]))
                        return {};
                }
            for (size_t k = 0; k < 3; ++k)
            {
                v.camera[k] = camera.GetPosition()[k];
                v.forward[k] = camera.GetForward()[k];
            }
            v.scale = s[0];
            v.height = height;
            v.projection_y = std::abs(camera.GetCameraData().proj[1][1]);
            v.near_distance = camera.GetNearPlane();
            v.threshold = threshold;
            v.full_detail = full;
            v.orthographic = camera.GetProjectionMode() == CameraProjectionMode::Orthographic;
            return v;
        }
    } // namespace
    void ClusterResidency::Register(graphics::MeshHandle mesh, const asset::ClusterCacheLoad &source)
    {
        if (!source.product || !source.serialized)
            return;
        auto &g = residents_[mesh];
        if (g.source.product && g.source.product->source_hash == source.product->source_hash &&
            g.source.product->settings_hash == source.product->settings_hash &&
            g.source.product->dependency_hash == source.product->dependency_hash)
            return;
        if (g.buffers[0].IsValid())
        {
            g.pending = source;
            g.attempted_revision = UINT64_MAX;
            return;
        }
        g = {};
        g.source = source;
    }
    void ClusterResidency::Release(Generation &g)
    {
        for (auto &b : g.buffers)
        {
            if (b.IsValid())
                backend_.DestroyBufferResource(b);
            b = {};
        }
        g.bytes = 0;
    }
    void ClusterResidency::Collect()
    {
        const auto completed = backend_.GetCompletedSubmissionSerial();
        std::erase_if(retired_,
                      [&](auto &r)
                      {
                          if (r.serial > completed)
                              return false;
                          Release(r.value);
                          return true;
                      });
        std::erase_if(retired_scratch_,
                      [&](auto &r)
                      {
                          if (r.serial > completed)
                              return false;
                          backend_.DestroyBufferResource(r.buffer);
                          return true;
                      });
    }
    bool ClusterResidency::Upload(Generation &g, const ClusterReferenceSettings &settings)
    {
        g.attempted_revision = settings.revision;
        const auto &source = g.pending.product ? g.pending : g.source;
        const auto &bytes = *source.serialized;
        const std::span blob(bytes);
        if (bytes.size() < 256)
        {
            status_.diagnostic = "invalid cluster upload artifact";
            return false;
        }
        const uint64_t vertex = Word64(blob, 184), index = Word64(blob, 192), metadata = Word64(blob, 200);
        if (vertex > bytes.size() || index > bytes.size() || metadata > bytes.size())
        {
            status_.diagnostic = "cluster upload offsets rejected";
            return false;
        }
        const std::array<uint64_t, 3> offsets{vertex, index, metadata};
        const auto &p = *source.product;
        const std::array<uint64_t, 3> sizes{p.vertices.size() * 56ull, p.indices.size() * 4ull,
                                            bytes.size() - metadata};
        uint64_t total = 0;
        for (auto size : sizes)
            total += Align(size);
        if (vertex > bytes.size() || index > bytes.size() || metadata > bytes.size() ||
            sizes[0] > bytes.size() - vertex || sizes[1] > bytes.size() - index)
        {
            status_.diagnostic = "cluster upload ranges rejected";
            return false;
        }
        if (total > settings.resident_budget ||
            status_.resident_bytes + status_.retired_bytes > settings.resident_budget - total)
        {
            status_.diagnostic = "resident budget includes active and retiring generations";
            return false;
        }
        Generation candidate;
        candidate.source = source;
        for(size_t k=0;k<4;++k)candidate.metadata_words[k]=uint32_t((Word64(blob,208+k*8)-metadata)/4);
        try
        {
            for (size_t k = 0; k < 3; ++k)
            {
                auto usage = graphics::BufferUsage::StorageRead;
                if (k == 0)
                    usage = usage | graphics::BufferUsage::Vertex;
                if (k == 1)
                    usage = usage | graphics::BufferUsage::Index;
                candidate.buffers[k] = backend_.CreateBuffer(
                    {graphics::BufferRole::Storage, graphics::BufferUpdateMode::Immutable,
                     size_t(Align(sizes[k])), usage},
                    blob.subspan(size_t(offsets[k]), size_t(sizes[k])));
                if (!candidate.buffers[k].IsValid() || (settings.fail_upload && k == 0))
                    throw std::runtime_error("cluster candidate upload rejected");
            }
        }
        catch (const std::exception &e)
        {
            Release(candidate);
            status_.diagnostic = e.what();
            return false;
        }
        candidate.bytes = total;
        candidate.generation = ++next_generation_;
        candidate.attempted_revision = settings.revision;
        if (g.buffers[0].IsValid())
            retired_.push_back({std::move(g), backend_.GetLastSubmittedSerial() + 1});
        g = std::move(candidate);
        return true;
    }
    void ClusterResidency::Prepare(std::span<const MeshProxy> proxies, const RenderCamera &camera,
                                   graphics::Extent2D extent, const ClusterReferenceSettings &settings)
    {
        Collect();
        const bool changed = settings.revision != settings_.revision;
        settings_ = settings;
        std::unordered_set<graphics::MeshHandle> referenced;
        for (const auto &proxy : proxies)
            referenced.insert(proxy.mesh);
        uint64_t retained_bytes = 0;
        for (auto &[mesh, g] : residents_)
        {
            const bool fits =
                g.bytes <= settings.resident_budget && retained_bytes <= settings.resident_budget - g.bytes;
            if (g.buffers[0].IsValid() && (!referenced.contains(mesh) || !fits))
            {
                auto source = g.source;
                retired_.push_back({std::move(g), backend_.GetLastSubmittedSerial() + 1});
                g = {};
                g.source = std::move(source);
            }
            retained_bytes += g.bytes;
        }
        status_.resident_bytes = status_.retired_bytes = status_.admitted_instances =
            status_.fallback_instances = 0;
        status_.selected_clusters = status_.selected_triangles = status_.scratch_bytes = 0;
        status_.command_capacity = status_.node_capacity = 0;
        if (changed)
            status_.diagnostic.clear();
        status_.scratch_bytes = scratch_capacity_ * backend_.GetFramesInFlight();
        for (const auto &r : retired_scratch_)
            status_.scratch_bytes += r.bytes;
        for (const auto &[mesh, g] : residents_)
            status_.resident_bytes += g.bytes;
        for (const auto &r : retired_)
            status_.retired_bytes += r.value.bytes;
        if (settings.mode == ClusterReferenceSettings::Mode::Source)
        {
            draws_.clear();
            const auto bytes = scratch_capacity_ * std::max(backend_.GetFramesInFlight(), 1u);
            if (scratch_.IsValid() && bytes > settings.scratch_budget)
            {
                retired_scratch_.push_back({scratch_, backend_.GetLastSubmittedSerial() + 1, bytes});
                scratch_ = {};
                scratch_capacity_ = 0;
            }
            return;
        }
        if (!backend_.GetCapabilities().SupportsComputeIndirect())
        {
            draws_.clear();
            status_.fallback_instances = proxies.size();
            status_.diagnostic = "unsupported backend; conventional geometry retained";
            return;
        }
        std::unordered_set<RenderableHandle> active;
        uint64_t scratch_requested = 0;
        for (const auto &proxy : proxies)
        {
            const auto i = residents_.find(proxy.mesh);
            const auto view = View(proxy, camera, extent.height, settings.threshold,
                                   settings.mode == ClusterReferenceSettings::Mode::Full);
            if (i == residents_.end() || !view)
            {
                ++status_.fallback_instances;
                draws_.erase(proxy.handle);
                continue;
            }
            auto &g = i->second;
            // Reserve against both generations before a replacement can publish.
            const auto per_frame =
                std::max(Scratch(*g.source.product), g.pending.product ? Scratch(*g.pending.product) : 0);
            const auto slots = std::max(backend_.GetFramesInFlight(), 1u);
            if (per_frame > settings.scratch_budget / slots ||
                scratch_requested > settings.scratch_budget / slots - per_frame)
            {
                ++status_.fallback_instances;
                draws_.erase(proxy.handle);
                status_.diagnostic = "whole instance rejected by scratch budget";
                continue;
            }
            if ((!g.buffers[0].IsValid() || g.pending.product || (changed && settings.reload)) &&
                g.attempted_revision != settings.revision)
            {
                const auto before = g.generation;
                if (!Upload(g, settings) && !g.buffers[0].IsValid())
                {
                    ++status_.fallback_instances;
                    draws_.erase(proxy.handle);
                    continue;
                }
                if (g.generation != before)
                {
                    status_.resident_bytes = 0;
                    status_.retired_bytes = 0;
                    for (const auto &[key, value] : residents_)
                        status_.resident_bytes += value.bytes;
                    for (const auto &r : retired_)
                        status_.retired_bytes += r.value.bytes;
                }
            }
            if (!g.buffers[0].IsValid())
            {
                ++status_.fallback_instances;
                draws_.erase(proxy.handle);
                continue;
            }
            if (g.bytes > settings.resident_budget)
            {
                ++status_.fallback_instances;
                draws_.erase(proxy.handle);
                status_.diagnostic = "whole instance rejected by resident budget";
                continue;
            }
            auto &draw = draws_[proxy.handle];
            if (settings.mode==ClusterReferenceSettings::Mode::Gpu)
            {
                draw.product=g.source.product;draw.geometry={{{0,g.buffers[0],0}},{g.buffers[1],0,graphics::IndexElementType::UInt32}};
                draw.clusters.clear();draw.view=*view;draw.generation=g.generation;
            }
            else if (changed || draw.generation != g.generation ||
                (settings.mode != ClusterReferenceSettings::Mode::Full && !(draw.view == *view)))
            {
                auto cut = settings.mode == ClusterReferenceSettings::Mode::Flat
                               ? resource::SelectClusterCutFlat(*g.source.product, *view)
                               : resource::SelectClusterCutBvh(*g.source.product, *view);
                resource::ValidateClusterReplacementCoverage(*g.source.product, cut);
                draw.product = g.source.product;
                draw.geometry = {{{0, g.buffers[0], 0}},
                                 {g.buffers[1], 0, graphics::IndexElementType::UInt32}};
                draw.clusters = std::move(cut);
                draw.view = *view;
                draw.generation = g.generation;
                ++status_.oracle_builds;
            }
            scratch_requested += per_frame;
            draw.metadata=g.buffers[2];draw.metadata_words=g.metadata_words;
            draw.metadata_bytes=Align(g.source.serialized->size()-Word64(*g.source.serialized,200));
            active.insert(proxy.handle);
            ++status_.admitted_instances;
            draw.bins.clear();
            for (uint32_t section = 0; section < draw.product->sections.size(); ++section)
            {
                const auto &record = draw.product->sections[section];
                const auto capacity = uint64_t(record.cluster_count) + 1;
                draw.bins.push_back({section, status_.command_capacity, capacity,
                                     proxy.GetMaterialForSection(record.material)});
                status_.command_capacity += capacity;
            }
            status_.node_capacity += draw.product->nodes.size();
            status_.selected_clusters += draw.clusters.size();
            status_.generation = std::max(status_.generation, g.generation);
            for (auto c : draw.clusters)
                status_.selected_triangles += draw.product->clusters[c].index_count / 3;
        }
        std::erase_if(draws_, [&](const auto &x) { return !active.contains(x.first); });
        if(settings.mode==ClusterReferenceSettings::Mode::Gpu) return;
        uint64_t old_scratch = 0;
        for (const auto &r : retired_scratch_)
            old_scratch += r.bytes;
        const uint64_t slots = std::max(backend_.GetFramesInFlight(), 1u);
        if (scratch_capacity_ * slots > settings.scratch_budget && scratch_.IsValid())
        {
            retired_scratch_.push_back(
                {scratch_, backend_.GetLastSubmittedSerial() + 1, scratch_capacity_ * slots});
            old_scratch += scratch_capacity_ * slots;
            scratch_ = {};
            scratch_capacity_ = 0;
        }
        if (scratch_requested > scratch_capacity_)
        {
            if (old_scratch + scratch_capacity_ * slots > settings.scratch_budget - scratch_requested * slots)
            {
                if (scratch_.IsValid())
                    retired_scratch_.push_back(
                        {scratch_, backend_.GetLastSubmittedSerial() + 1, scratch_capacity_ * slots});
                scratch_ = {};
                scratch_capacity_ = 0;
                draws_.clear();
                status_.fallback_instances += status_.admitted_instances;
                status_.admitted_instances = 0;
                status_.selected_clusters = status_.selected_triangles = 0;
                status_.command_capacity = status_.node_capacity = 0;
                status_.scratch_bytes = 0;
                for (const auto &r : retired_scratch_)
                    status_.scratch_bytes += r.bytes;
                status_.diagnostic = "scratch replacement awaits retiring generation";
                return;
            }
            graphics::BufferHandle next;
            try
            {
                next = backend_.CreateBuffer({graphics::BufferRole::Storage,
                                              graphics::BufferUpdateMode::GpuOnly, size_t(scratch_requested),
                                              graphics::BufferUsage::StorageRead |
                                                  graphics::BufferUsage::StorageWrite |
                                                  graphics::BufferUsage::Indirect},
                                             {});
            }
            catch (const std::exception &e)
            {
                status_.diagnostic = e.what();
            }
            if (!next.IsValid())
            {
                draws_.clear();
                status_.fallback_instances += status_.admitted_instances;
                status_.admitted_instances = 0;
                status_.selected_clusters = status_.selected_triangles = status_.command_capacity =
                    status_.node_capacity = 0;
                status_.scratch_bytes = scratch_capacity_ * slots + old_scratch;
                status_.diagnostic = "selection scratch allocation failed";
                return;
            }
            if (scratch_.IsValid())
                retired_scratch_.push_back(
                    {scratch_, backend_.GetLastSubmittedSerial() + 1, scratch_capacity_ * slots});
            scratch_ = next;
            scratch_capacity_ = scratch_requested;
        }
        status_.scratch_bytes = scratch_capacity_ * slots;
        for (const auto &r : retired_scratch_)
            status_.scratch_bytes += r.bytes;
    }
    const ClusterReferenceDraw *ClusterResidency::Find(RenderableHandle handle) const
    {
        const auto i = draws_.find(handle);
        return i == draws_.end() ? nullptr : &i->second;
    }
    void ClusterResidency::Cleanup()
    {
        for (auto &[key, g] : residents_)
            Release(g);
        for (auto &r : retired_)
            Release(r.value);
        for (auto r : retired_scratch_)
            backend_.DestroyBufferResource(r.buffer);
        if (scratch_.IsValid())
            backend_.DestroyBufferResource(scratch_);
        residents_.clear();
        retired_.clear();
        draws_.clear();
        retired_scratch_.clear();
        scratch_ = {};
        scratch_capacity_ = 0;
    }
} // namespace kpengine::render
