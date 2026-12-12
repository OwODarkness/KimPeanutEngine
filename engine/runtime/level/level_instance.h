#ifndef KPENGINE_RUNTIME_LEVEL_LEVEL_INSTANCE_H
#define KPENGINE_RUNTIME_LEVEL_LEVEL_INSTANCE_H

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

#include "asset/asset.h"
#include "asset/level.h"
#include "gameplay/actor/actor_types.h"
#include "gameplay/factory/camera_actor_factory.h"
#include "gameplay/factory/directional_light_actor_factory.h"
#include "gameplay/factory/particle_emitter_actor_factory.h"
#include "gameplay/factory/point_light_actor_factory.h"
#include "gameplay/factory/spot_light_actor_factory.h"
#include "gameplay/factory/static_mesh_actor_factory.h"
#include "render/environment_source.h"

namespace kpengine::asset
{
    class AssetManager;
}

namespace kpengine::gameplay
{
    class GameplayWorld;
}

namespace kpengine::runtime
{
    enum class LevelInstanceError
    {
        None,
        InvalidState,
        InvalidLevelAsset,
        DependencyResolutionFailed,
        InvalidModelResource,
        MissingMeshGeometry,
        InvalidMeshAsset,
        InvalidMeshData,
        InvalidMaterialResource,
        ActorCreationFailed,
        InvalidEnvironmentResource,
        EnvironmentSourceCreationFailed,
    };

    struct LevelInstanceResult
    {
        LevelInstanceError error = LevelInstanceError::None;
        std::string diagnostic;

        bool IsSuccess() const { return error == LevelInstanceError::None; }
        explicit operator bool() const { return IsSuccess(); }
    };

    using StaticMeshActorFactory = std::function<gameplay::ActorHandle(
        gameplay::GameplayWorld &, const gameplay::StaticMeshActorDesc &)>;

    using DirectionalLightActorFactory = std::function<gameplay::ActorHandle(
        gameplay::GameplayWorld &, const gameplay::DirectionalLightActorDesc &)>;
    using PointLightActorFactory = std::function<gameplay::ActorHandle(
        gameplay::GameplayWorld &, const gameplay::PointLightActorDesc &)>;
    using SpotLightActorFactory = std::function<gameplay::ActorHandle(
        gameplay::GameplayWorld &, const gameplay::SpotLightActorDesc &)>;
    using CameraActorFactory = std::function<gameplay::ActorHandle(
        gameplay::GameplayWorld &, const gameplay::CameraActorDesc &)>;
    using ParticleEmitterActorFactory = std::function<gameplay::ActorHandle(
        gameplay::GameplayWorld &, const gameplay::ParticleEmitterActorDesc &)>;

    struct LevelActorFactorySet
    {
        StaticMeshActorFactory static_mesh;
        DirectionalLightActorFactory directional_light;
        PointLightActorFactory point_light;
        SpotLightActorFactory spot_light;
        CameraActorFactory camera;
        ParticleEmitterActorFactory particle_emitter;
    };

    class LevelInstance final
    {
    public:
        LevelInstance(asset::AssetManager &asset_manager, gameplay::GameplayWorld &gameplay_world,
                      LevelActorFactorySet factories = {},
                      render::IEnvironmentSourceSink *environment_source_sink = nullptr);
        LevelInstance(asset::AssetManager &asset_manager, gameplay::GameplayWorld &gameplay_world,
                      StaticMeshActorFactory static_mesh_factory);
        ~LevelInstance();

        LevelInstance(const LevelInstance &) = delete;
        LevelInstance &operator=(const LevelInstance &) = delete;
        LevelInstance(LevelInstance &&) = delete;
        LevelInstance &operator=(LevelInstance &&) = delete;

        LevelInstanceResult Instantiate(const asset::AssetID &level_asset);
        void Unload();

        // Runtime startup supplies the engine-owned fallback Material after
        // Render preparation has made its dependency graph available.
        void SetErrorMaterialAsset(asset::AssetID material_asset) noexcept
        {
            error_material_asset_ = material_asset;
        }

        bool IsActive() const { return active_; }
        asset::AssetID GetLevelAsset() const { return active_level_asset_; }
        std::size_t GetActorCount() const { return actor_by_authored_id_.size(); }
        std::optional<gameplay::ActorHandle> FindActor(const std::string &authored_id) const;
        std::optional<gameplay::ActorHandle> GetPreferredCameraActor() const;

    private:
        struct PendingActor
        {
            std::string authored_id;
            std::string name;
            const char *kind = "actor";
            std::variant<gameplay::StaticMeshActorDesc,
                         gameplay::DirectionalLightActorDesc,
                         gameplay::PointLightActorDesc,
                         gameplay::SpotLightActorDesc,
                         gameplay::CameraActorDesc,
                         gameplay::ParticleEmitterActorDesc>
                description;
        };

        LevelInstanceResult BuildPendingActor(const asset::AssetID &level_asset,
                                              const asset::LevelObject &object,
                                              PendingActor &pending,
                                              std::unordered_set<std::string> &authored_ids) const;
        LevelInstanceResult BuildStaticMeshDescription(const asset::AssetID &level_asset,
                                                       const asset::LevelStaticMeshRecord &record,
                                                       gameplay::StaticMeshActorDesc &description) const;
        LevelInstanceResult BuildEnvironmentDescription(const asset::AssetID &level_asset,
                                                        const asset::LevelEnvironmentRecord &record,
                                                        render::EnvironmentSourceDesc &description) const;
        void Rollback(const std::vector<gameplay::ActorHandle> &created_handles);

        asset::AssetManager &asset_manager_;
        gameplay::GameplayWorld &gameplay_world_;
        LevelActorFactorySet factories_;
        render::IEnvironmentSourceSink *environment_source_sink_ = nullptr;
        asset::AssetID error_material_asset_;

        bool active_ = false;
        asset::AssetID active_level_asset_;
        std::unordered_map<std::string, gameplay::ActorHandle> actor_by_authored_id_;
        std::vector<gameplay::ActorHandle> creation_order_;
        render::EnvironmentSourceHandle environment_source_handle_;
    };
}

#endif
