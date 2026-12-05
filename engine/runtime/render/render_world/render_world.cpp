#include "render_world.h"

#include <algorithm>
#include <type_traits>

namespace kpengine::render
{
    namespace
    {
        bool IsRigidUpdate(const MeshProxy &old, const MeshProxyDesc &next)
        {
            return old.mesh == next.mesh && old.material == next.material &&
                old.section_materials == next.section_materials && old.lod_bias == next.lod_bias &&
                old.flags.visible == next.flags.visible && old.flags.opaque == next.flags.opaque &&
                old.flags.casts_shadow == next.flags.casts_shadow && old.flags.selected == next.flags.selected &&
                old.world_transform.scale_ == next.world_transform.scale_ &&
                (old.world_transform.position_ != next.world_transform.position_ ||
                 old.world_transform.rotator_ != next.world_transform.rotator_);
        }
    }

    RenderableHandle RenderWorld::EnqueueCreate(const MeshProxyDesc &desc)
    {
        std::scoped_lock lock(mutex_);
        const RenderableHandle handle = handles_.Create();
        pending_commands_.push_back({CreateMeshProxyCommand{handle, desc}});
        return handle;
    }

    bool RenderWorld::EnqueueUpdate(RenderableHandle handle, const MeshProxyDesc &desc)
    {
        std::scoped_lock lock(mutex_);
        if (!handles_.IsHandleValid(handle))
        {
            return false;
        }
        pending_commands_.push_back({UpdateMeshProxyCommand{handle, desc}});
        return true;
    }

    bool RenderWorld::EnqueueDestroy(RenderableHandle handle)
    {
        std::scoped_lock lock(mutex_);
        if (!handles_.IsHandleValid(handle))
        {
            return false;
        }
        pending_commands_.push_back({DestroyMeshProxyCommand{handle}});
        return true;
    }

    void RenderWorld::ApplyPendingCommands()
    {
        std::scoped_lock lock(mutex_);
        bool changed = false;
        bool structural_change = false;
        for (const MeshProxyCommand &command : pending_commands_)
        {
            std::visit(
                [this, &changed, &structural_change](const auto &value)
                {
                    using Command = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<Command, CreateMeshProxyCommand>)
                    {
                        if (handles_.IsHandleValid(value.handle) &&
                            proxies_.find(value.handle.id) == proxies_.end())
                        {
                            proxies_.emplace(value.handle.id, MakeProxy(value.handle, value.desc));
                            structural_change = true;
                            changed = true;
                        }
                    }
                    else if constexpr (std::is_same_v<Command, UpdateMeshProxyCommand>)
                    {
                        const auto it = proxies_.find(value.handle.id);
                        if (it != proxies_.end() && it->second.handle == value.handle)
                        {
                            structural_change = structural_change || !IsRigidUpdate(it->second, value.desc);
                            it->second = MakeProxy(value.handle, value.desc);
                            changed = true;
                        }
                    }
                    else
                    {
                        const auto it = proxies_.find(value.handle.id);
                        if (it != proxies_.end() && it->second.handle == value.handle)
                        {
                            proxies_.erase(it);
                            structural_change = true;
                            handles_.Destroy(value.handle);
                            changed = true;
                        }
                    }
                },
                command);
        }
        pending_commands_.clear();
        if (changed && ++revision_ == 0)
        {
            ++revision_;
        }
        if (structural_change && ++structural_revision_ == 0) ++structural_revision_;
    }

    std::vector<MeshProxy> RenderWorld::Snapshot() const
    {
        std::scoped_lock lock(mutex_);
        std::vector<MeshProxy> snapshot;
        snapshot.reserve(proxies_.size());
        for (const auto &[id, proxy] : proxies_)
        {
            (void)id;
            snapshot.push_back(proxy);
        }
        std::sort(snapshot.begin(), snapshot.end(),
                  [](const MeshProxy &lhs, const MeshProxy &rhs)
                  { return lhs.handle.id < rhs.handle.id; });
        return snapshot;
    }

    uint64_t RenderWorld::GetRevision() const
    {
        std::scoped_lock lock(mutex_);
        return revision_;
    }

    uint64_t RenderWorld::GetStructuralRevision() const
    {
        std::scoped_lock lock(mutex_);
        return structural_revision_;
    }

    std::optional<MeshProxy> RenderWorld::Find(RenderableHandle handle) const
    {
        std::scoped_lock lock(mutex_);
        const auto it = proxies_.find(handle.id);
        return it != proxies_.end() && it->second.handle == handle
                   ? std::optional<MeshProxy>{it->second}
                   : std::nullopt;
    }

    bool RenderWorld::IsRegistered(RenderableHandle handle) const
    {
        std::scoped_lock lock(mutex_);
        return IsHandleRegistered(handle);
    }

    void RenderWorld::Clear()
    {
        std::scoped_lock lock(mutex_);
        const bool changed = !proxies_.empty() || !pending_commands_.empty();
        proxies_.clear();
        pending_commands_.clear();
        handles_ = {};
        if (changed && ++revision_ == 0)
        {
            ++revision_;
        }
        if (changed && ++structural_revision_ == 0) ++structural_revision_;
    }

    bool RenderWorld::IsHandleRegistered(RenderableHandle handle) const
    {
        const auto it = proxies_.find(handle.id);
        return it != proxies_.end() && it->second.handle == handle;
    }

    MeshProxy RenderWorld::MakeProxy(RenderableHandle handle, const MeshProxyDesc &desc)
    {
        return {handle, desc.mesh, desc.material, desc.section_materials,
                desc.world_transform, desc.world_bounds, desc.flags, desc.lod_bias};
    }
}
