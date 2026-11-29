#include "asset_manager.h"
#include <array>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <limits>
#include <magic_enum/magic_enum.hpp>
#include <stdexcept>
#include <thread>
#if defined(KPENGINE_ENABLE_FOREIGN_MODEL_COMPAT)
#include "assimp_model_loader.h"
#endif
#include "native_model_loader.h"
#include "native_texture_loader.h"
#include "native_audio_loader.h"
#include "image_io/image_io.h"
#include "shader_program_loader.h"
#include "miniaudio_audio_loader.h"
#include "material_loader.h"
#include "level_loader.h"
#include "pipeline_loader.h"
#include "data/texture_mipmap.h"
#include "utility.h"
#include "model.h"
#include "mesh.h"
#include "texture.h"
#include "audio.h"
#include "asset_load_observation_internal.h"
#include "log/logger.h"

namespace kpengine::asset
{
    namespace
    {
        constexpr uint32_t kMaxImportedHdrWidth = 4096;

        uint64_t ElapsedMicroseconds(
            std::chrono::steady_clock::time_point begin,
            std::chrono::steady_clock::time_point end) noexcept
        {
            if (end <= begin)
            {
                return 0;
            }
            const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(end - begin);
            return elapsed.count() < 0 ? 0 : static_cast<uint64_t>(elapsed.count());
        }

        const char *PhaseName(AssetLoadPhase phase) noexcept
        {
            switch (phase)
            {
            case AssetLoadPhase::CacheLookup:
                return "cache lookup";
            case AssetLoadPhase::WaitingForLoader:
                return "loader wait";
            case AssetLoadPhase::LoadSource:
                return "source load";
            case AssetLoadPhase::ResolveDependencies:
                return "dependency resolution";
            case AssetLoadPhase::Register:
                return "registration";
            }
            return "unknown phase";
        }

        std::string DisplayPath(const std::string &path)
        {
            try
            {
                std::string normalized =
                    std::filesystem::path(path).lexically_normal().generic_string();
                while (normalized.size() > 1 && normalized.back() == '/')
                {
                    normalized.pop_back();
                }
                const std::string asset_root =
                    std::filesystem::path(GetAssetDirectory()).lexically_normal().generic_string();
                const std::string normalized_key = CanonicalAssetPathKey(normalized);
                std::string root_key = CanonicalAssetPathKey(asset_root);
                while (root_key.size() > 1 && root_key.back() == '/')
                {
                    root_key.pop_back();
                }
                if (normalized_key == root_key ||
                    (normalized_key.size() > root_key.size() &&
                     normalized_key.compare(0, root_key.size(), root_key) == 0 &&
                     normalized_key[root_key.size()] == '/'))
                {
                    if (normalized_key == root_key)
                    {
                        return "<asset directory>";
                    }
                    return normalized.substr(root_key.size() + 1);
                }

                const std::string filename = std::filesystem::path(normalized).filename().generic_string();
                return filename.empty() ? "<asset directory>" : filename;
            }
            catch (...)
            {
                return "<asset path unavailable>";
            }
        }

        std::optional<uint64_t> ProbeSourceFileSize(const std::string &path) noexcept
        {
            try
            {
                std::error_code error;
                const uintmax_t size = std::filesystem::file_size(path, error);
                if (error || size > std::numeric_limits<uint64_t>::max())
                {
                    return std::nullopt;
                }
                return static_cast<uint64_t>(size);
            }
            catch (...)
            {
                return std::nullopt;
            }
        }

        bool CheckedAdd(uint64_t &total, uint64_t value) noexcept
        {
            if (std::numeric_limits<uint64_t>::max() - total < value)
            {
                return false;
            }
            total += value;
            return true;
        }

        bool CheckedMultiply(uint64_t left, uint64_t right, uint64_t &result) noexcept
        {
            if (left != 0 && right > std::numeric_limits<uint64_t>::max() / left)
            {
                return false;
            }
            result = left * right;
            return true;
        }

        std::optional<uint64_t> MeshPayloadSize(const MeshPtr &mesh) noexcept
        {
            if (!mesh || !mesh->data)
            {
                return std::nullopt;
            }

            uint64_t total = 0;
            uint64_t bytes = 0;
            if (!CheckedMultiply(static_cast<uint64_t>(mesh->data->vertices.size()),
                                 static_cast<uint64_t>(sizeof(Vertex)), bytes) ||
                !CheckedAdd(total, bytes) ||
                !CheckedMultiply(static_cast<uint64_t>(mesh->data->indices.size()),
                                 static_cast<uint64_t>(sizeof(uint32_t)), bytes) ||
                !CheckedAdd(total, bytes) ||
                !CheckedMultiply(static_cast<uint64_t>(mesh->data->sections.size()),
                                 static_cast<uint64_t>(sizeof(MeshSection)), bytes) ||
                !CheckedAdd(total, bytes))
            {
                return std::nullopt;
            }
            if (!CheckedMultiply(static_cast<uint64_t>(mesh->data->materials.size()),
                                 static_cast<uint64_t>(sizeof(MeshMaterial)), bytes) ||
                !CheckedAdd(total, bytes))
            {
                return std::nullopt;
            }
            for (const MeshMaterial &material : mesh->data->materials)
            {
                const std::array<const std::string *, 5> strings = {
                    &material.name, &material.base_color_texture, &material.normal_texture,
                    &material.metallic_roughness_texture, &material.occlusion_texture};
                for (const std::string *const value : strings)
                {
                    if (!CheckedAdd(total, static_cast<uint64_t>(value->size())))
                    {
                        return std::nullopt;
                    }
                }
                if (!CheckedAdd(total, static_cast<uint64_t>(material.emissive_texture.size())))
                {
                    return std::nullopt;
                }
            }
            return total;
        }

        std::optional<uint64_t> MeasureDecodedPayload(
            AssetManager &manager,
            const AssetRegisterInfo &info) noexcept
        {
            if (const auto texture = std::dynamic_pointer_cast<TextureResource>(info.resource))
            {
                if (!texture->data ||
                    texture->data->pixels.size() > std::numeric_limits<uint64_t>::max())
                {
                    return std::nullopt;
                }
                return static_cast<uint64_t>(texture->data->GetTotalByteCount());
            }
            if (const auto audio = std::dynamic_pointer_cast<AudioResource>(info.resource))
            {
                if (!audio->data)
                {
                    return std::nullopt;
                }
                uint64_t bytes = 0;
                return CheckedMultiply(static_cast<uint64_t>(audio->data->pcm.size()),
                                       static_cast<uint64_t>(sizeof(float)), bytes)
                           ? std::optional<uint64_t>(bytes)
                           : std::nullopt;
            }
            if (const auto mesh = std::dynamic_pointer_cast<MeshResource>(info.resource))
            {
                return MeshPayloadSize(mesh);
            }
            if (std::dynamic_pointer_cast<ModelResource>(info.resource) != nullptr)
            {
                uint64_t total = 0;
                for (const AssetOwnedChildInfo &child : info.owned_children)
                {
                    if (const auto mesh = std::dynamic_pointer_cast<MeshResource>(child.resource))
                    {
                        const std::optional<uint64_t> mesh_bytes = MeshPayloadSize(mesh);
                        if (!mesh_bytes || !CheckedAdd(total, *mesh_bytes))
                        {
                            return std::nullopt;
                        }
                    }
                }
                for (const AssetID &dependency : info.dependencies)
                {
                    if (dependency.type != AssetType::KPAT_Mesh)
                    {
                        continue;
                    }
                    const MeshPtr mesh = manager.GetResource<MeshResource>(dependency);
                    const std::optional<uint64_t> mesh_bytes = MeshPayloadSize(mesh);
                    if (!mesh_bytes || !CheckedAdd(total, *mesh_bytes))
                    {
                        return std::nullopt;
                    }
                }
                return total;
            }
            return std::nullopt;
        }

        class ObservedOperation
        {
        public:
            ObservedOperation(
                std::shared_ptr<detail::AssetLoadSessionState> state,
                AssetLoadOperationID operation)
                : state_(std::move(state)), operation_(operation)
            {
            }

            ~ObservedOperation() noexcept
            {
                if (IsActive())
                {
                    Finish(AssetLoadState::Failed, std::nullopt, std::nullopt,
                           "observation ended before the load reached a terminal state");
                }
            }

            bool IsActive() const noexcept
            {
                return state_ != nullptr && operation_ != 0 && !finished_;
            }

            void SetPhase(AssetLoadPhase phase) noexcept
            {
                if (IsActive())
                {
                    state_->UpdatePhase(operation_, phase);
                }
            }

            void SetTiming(const AssetLoadTiming &timing) noexcept
            {
                if (timing.cache_lookup_us != 0)
                {
                    timing_.cache_lookup_us = timing.cache_lookup_us;
                }
                if (timing.loader_queue_wait_us != 0)
                {
                    timing_.loader_queue_wait_us = timing.loader_queue_wait_us;
                }
                if (timing.source_load_us != 0)
                {
                    timing_.source_load_us = timing.source_load_us;
                }
                if (timing.dependency_wait_us != 0)
                {
                    timing_.dependency_wait_us = timing.dependency_wait_us;
                }
                if (timing.registration_us != 0)
                {
                    timing_.registration_us = timing.registration_us;
                }
                if (timing.inclusive_elapsed_us != 0)
                {
                    timing_.inclusive_elapsed_us = timing.inclusive_elapsed_us;
                }
                if (IsActive())
                {
                    state_->UpdateTiming(operation_, timing_);
                }
            }

            void SetSizeCost(const AssetLoadSizeCost &size_cost) noexcept
            {
                if (size_cost.source_file_bytes)
                {
                    size_cost_.source_file_bytes = size_cost.source_file_bytes;
                }
                if (size_cost.decoded_payload_bytes)
                {
                    size_cost_.decoded_payload_bytes = size_cost.decoded_payload_bytes;
                }
                if (IsActive())
                {
                    state_->UpdateSizeCost(operation_, size_cost_);
                }
            }

            void SetKnownChildren(uint32_t known_children) noexcept
            {
                if (IsActive())
                {
                    state_->SetKnownChildren(operation_, known_children);
                }
            }

            void ChildCompleted() noexcept
            {
                if (IsActive())
                {
                    state_->ChildCompleted(operation_);
                }
            }

            void Succeed(AssetLoadDisposition disposition, const AssetID &result) noexcept
            {
                Finish(AssetLoadState::Succeeded, disposition, result, {});
            }

            void Fail(const std::string &diagnostic) noexcept
            {
                Finish(AssetLoadState::Failed, std::nullopt, std::nullopt, diagnostic);
            }

            AssetLoadOperationID ID() const noexcept { return operation_; }

        private:
            void Finish(
                AssetLoadState state,
                std::optional<AssetLoadDisposition> disposition,
                std::optional<AssetID> result,
                const std::string &diagnostic) noexcept
            {
                if (!IsActive())
                {
                    return;
                }
                state_->Complete(operation_, state, disposition, result, timing_, size_cost_, diagnostic);
                finished_ = true;
            }

            std::shared_ptr<detail::AssetLoadSessionState> state_;
            AssetLoadOperationID operation_ = 0;
            AssetLoadTiming timing_{};
            AssetLoadSizeCost size_cost_{};
            bool finished_ = false;
        };

        std::string MakeDiagnostic(
            AssetLoadOperationID operation,
            const std::string &display_path,
            AssetLoadPhase phase,
            const std::string &reason)
        {
            try
            {
                return "operation " + std::to_string(operation) + " [" + display_path + "] " +
                       PhaseName(phase) + ": " + reason;
            }
            catch (...)
            {
                return "asset load observation failure";
            }
        }

        uint16_t FloatToHalf(float value)
        {
            uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            const uint16_t sign = static_cast<uint16_t>((bits >> 16) & 0x8000u);
            const uint32_t exponent = (bits >> 23) & 0xffu;
            uint32_t mantissa = bits & 0x7fffffu;
            if (exponent == 0xffu)
            {
                return static_cast<uint16_t>(sign | 0x7c00u | (mantissa != 0 ? 0x0200u : 0u));
            }

            int32_t half_exponent = static_cast<int32_t>(exponent) - 127 + 15;
            if (half_exponent >= 31)
            {
                return static_cast<uint16_t>(sign | 0x7c00u);
            }
            if (half_exponent <= 0)
            {
                if (half_exponent < -10)
                {
                    return sign;
                }
                mantissa = (mantissa | 0x800000u) >> (1 - half_exponent);
                return static_cast<uint16_t>(sign | ((mantissa + 0x1000u) >> 13));
            }
            mantissa += 0x1000u;
            if ((mantissa & 0x800000u) != 0)
            {
                mantissa = 0;
                ++half_exponent;
                if (half_exponent >= 31)
                {
                    return static_cast<uint16_t>(sign | 0x7c00u);
                }
            }
            return static_cast<uint16_t>(sign |
                                         (static_cast<uint16_t>(half_exponent) << 10) |
                                         (mantissa >> 13));
        }

        data::TextureData ConvertHdrTexture(const image_io::ImageBuffer &image)
        {
            data::TextureData output{};
            const uint32_t divisor = std::max(1u,
                (image.width + kMaxImportedHdrWidth - 1) / kMaxImportedHdrWidth);
            output.width = std::max(1u, image.width / divisor);
            output.height = std::max(1u, image.height / divisor);
            output.format = TextureFormat::TEXTURE_FORMAT_RGBA16F;
            output.pixels.resize(static_cast<size_t>(output.width) * output.height * 8);

            for (uint32_t y = 0; y < output.height; ++y)
            {
                const uint32_t source_y = std::min(y * divisor, image.height - 1);
                for (uint32_t x = 0; x < output.width; ++x)
                {
                    const uint32_t source_x = std::min(x * divisor, image.width - 1);
                    const size_t source_offset =
                        (static_cast<size_t>(source_y) * image.width + source_x) * 4 * sizeof(float);
                    const size_t output_offset =
                        (static_cast<size_t>(y) * output.width + x) * 4 * sizeof(uint16_t);
                    for (size_t channel = 0; channel < 4; ++channel)
                    {
                        float value = 0.0f;
                        std::memcpy(&value,
                                    image.pixels.data() + source_offset + channel * sizeof(float),
                                    sizeof(value));
                        const uint16_t half = FloatToHalf(value);
                        std::memcpy(output.pixels.data() + output_offset + channel * sizeof(uint16_t),
                                    &half, sizeof(half));
                    }
                }
            }
            return output;
        }
    }

    AssetManager AssetManager::instance_;
    AssetManager::~AssetManager() = default;
    AssetManager::AssetManager()
#if defined(KPENGINE_ENABLE_FOREIGN_MODEL_COMPAT)
                                   : model_loader_(std::make_unique<Assimp_ModelLoader>()),
#else
                                   : model_loader_(nullptr),
#endif
                                   native_model_loader_(std::make_unique<NativeModelLoader>(
                                       std::filesystem::path(GetRuntimeArchiveDirectory()))),
                                   native_texture_loader_(std::make_unique<NativeTextureLoader>(
                                       std::filesystem::path(GetRuntimeArchiveDirectory()))),
                                   native_audio_loader_(std::make_unique<NativeAudioLoader>()),
                                   shader_program_loader_(std::make_unique<ShaderProgramLoader>()),
                                   audio_loader_(std::make_unique<MiniAudio_AudioLoader>()),
                                   material_loader_(std::make_unique<MaterialLoader>()),
                                   level_loader_(std::make_unique<LevelLoader>())
    {
        std::string diagnostic;
        if (!RegisterBuiltInAssetTypes(diagnostic))
        {
            throw std::logic_error("failed to register built-in Asset types: " + diagnostic);
        }
    }

    std::string AssetManager::Key(const std::string &path)
    {
        return CanonicalAssetPathKey(path);
    }

    bool AssetManager::RegisterAssetType(AssetTypeDescriptor descriptor,
                                         std::string &diagnostic)
    {
        std::lock_guard<std::recursive_mutex> lock(state_mutex_);
        return type_registry_.Register(std::move(descriptor), diagnostic);
    }

    bool AssetManager::RegisterBuiltInAssetTypes(std::string &diagnostic)
    {
        const auto register_type = [this, &diagnostic](
                                       AssetType type, const char *name,
                                       std::vector<std::string> extensions,
                                       AssetLoaderConcurrency concurrency)
        {
            AssetTypeDescriptor descriptor{};
            descriptor.type = type;
            descriptor.name = name;
            descriptor.extensions = std::move(extensions);
            descriptor.concurrency = concurrency;
            descriptor.loader = [this, type](const std::string &path, AssetRegisterInfo &info)
            { return LoadBuiltInAsset(path, type, info); };
            return RegisterAssetType(std::move(descriptor), diagnostic);
        };

        return register_type(AssetType::KPAT_Model, "KPAT_Model",
                             {"model", "obj", "fbx", "gltf", "glb"},
                             AssetLoaderConcurrency::Serialized) &&
               register_type(AssetType::KPAT_Mesh, "KPAT_Mesh", {},
                             AssetLoaderConcurrency::Serialized) &&
               register_type(AssetType::KPAT_Texture, "KPAT_Texture",
                             {"texture", "png", "jpg", "jpeg", "tga", "hdr"},
                             AssetLoaderConcurrency::Parallel) &&
               register_type(AssetType::KPAT_Audio, "KPAT_Audio",
                             {"wav", "mp3", "flac", "ogg", "audio"},
                             AssetLoaderConcurrency::Serialized) &&
               register_type(AssetType::KPAT_Shader, "KPAT_Shader",
                             {"vert", "vs", "frag", "fs", "geom", "gs", "comp", "cs", "spv"},
                             AssetLoaderConcurrency::Parallel) &&
               register_type(AssetType::KPAT_ShaderProgram, "KPAT_ShaderProgram", {"shader"},
                             AssetLoaderConcurrency::Parallel) &&
               register_type(AssetType::KPAT_Material, "KPAT_Material", {"material"},
                             AssetLoaderConcurrency::Parallel) &&
               register_type(AssetType::KPAT_RenderPipeline, "KPAT_RenderPipeline", {"renderpipeline"},
                             AssetLoaderConcurrency::Parallel) &&
               register_type(AssetType::KPAT_Level, "KPAT_Level", {"level"},
                             AssetLoaderConcurrency::Parallel);
    }

    AssetType AssetManager::ResolveAssetType(std::string_view extension,
                                             std::string &diagnostic)
    {
        std::lock_guard<std::recursive_mutex> lock(state_mutex_);
        if (!type_registry_.Seal(diagnostic))
        {
            return AssetType::Undefined;
        }
        const AssetTypeDescriptor *const descriptor =
            type_registry_.FindByExtension(extension);
        if (descriptor == nullptr)
        {
            diagnostic = "unsupported asset extension";
            return AssetType::Undefined;
        }
        return descriptor->type;
    }

    AssetID AssetManager::LoadSync(const std::string &path)
    {
        // Share ordinary root requests before entering the loader pipeline.
        // Session loads intentionally stay on the observation path so each
        // caller retains its own operation record.
        const std::string key = Key(path);
        std::shared_ptr<std::promise<AssetID>> promise;
        std::shared_future<AssetID> existing;
        {
            std::lock_guard<std::mutex> lock(in_flight_mutex_);
            const auto found = in_flight_loads_.find(key);
            if (found != in_flight_loads_.end())
            {
                existing = found->second.result;
            }
            else
            {
                promise = std::make_shared<std::promise<AssetID>>();
                in_flight_loads_.emplace(key,
                                         InFlightLoad{promise->get_future().share()});
            }
        }
        if (existing.valid())
        {
            return existing.get();
        }

        try
        {
            const AssetID result =
                LoadSyncInternal(path, nullptr, std::nullopt, std::nullopt);
            promise->set_value(result);
            {
                std::lock_guard<std::mutex> lock(in_flight_mutex_);
                in_flight_loads_.erase(key);
            }
            return result;
        }
        catch (...)
        {
            promise->set_exception(std::current_exception());
            {
                std::lock_guard<std::mutex> lock(in_flight_mutex_);
                in_flight_loads_.erase(key);
            }
            throw;
        }
    }

    AssetLoadSession AssetManager::BeginLoadObservation()
    {
        return AssetLoadSession(std::make_shared<detail::AssetLoadSessionState>(
            detail::AllocateAssetLoadSessionID()));
    }

    void AssetManager::SetTextureVariantProfile(TextureVariantProfile profile)
    {
        std::lock_guard<std::mutex> lock(load_mutex_);
        material_loader_->SetTextureVariantProfile(profile);
    }

    void AssetManager::SetInitialTextureMipLevelCount(std::uint32_t mip_level_count)
    {
        std::lock_guard<std::mutex> lock(load_mutex_);
        native_texture_loader_->SetInitialMipLevelCount(mip_level_count);
    }

    AssetID AssetManager::LoadSync(
        const std::string &path,
        const AssetLoadSession &session)
    {
        return LoadSyncInternal(path, session.state_, std::nullopt, std::nullopt);
    }

    AssetID AssetManager::LoadSyncInternal(
        const std::string &path,
        const std::shared_ptr<detail::AssetLoadSessionState> &session_state,
        std::optional<AssetLoadOperationID> parent_operation,
        std::optional<AssetLoadOperationID> reserved_operation)
    {
        const std::string extension = GetFileExtension(path);
        std::string type_diagnostic;
        const AssetType type = ResolveAssetType(extension, type_diagnostic);
        const bool can_record = session_state &&
                                (reserved_operation.has_value() ||
                                 parent_operation.has_value() ||
                                 !session_state->IsSealed());
        const std::shared_ptr<detail::AssetLoadSessionState> observation_state =
            can_record ? session_state : nullptr;
        const std::string display_path = observation_state ? DisplayPath(path) : std::string{};
        const AssetLoadOperationID operation_id = reserved_operation
                                                       ? *reserved_operation
                                                       : (observation_state
                                                              ? observation_state->BeginOperation(
                                                                    display_path, type,
                                                                    parent_operation)
                                                              : 0);
        ObservedOperation observation(observation_state, operation_id);
        const auto cancelled = [&observation, &display_path, &session_state](
                                   AssetLoadPhase phase) noexcept
        {
            if (!session_state || !session_state->IsCancellationRequested())
            {
                return false;
            }
            if (observation.IsActive())
            {
                observation.Fail(MakeDiagnostic(observation.ID(), display_path, phase,
                                                "asset load cancelled"));
            }
            return true;
        };

        if (cancelled(AssetLoadPhase::CacheLookup))
        {
            return AssetID();
        }

        if (extension.empty())
        {
            if (observation.IsActive())
            {
                observation.Fail(MakeDiagnostic(observation.ID(), display_path,
                                                AssetLoadPhase::CacheLookup,
                                                "path has no recognized extension"));
            }
            return AssetID();
        }

        if (type == AssetType::Undefined)
        {
            KP_LOG("AssetManagerLog", LOG_LEVEL_WARNING,
                   "Unrecognize asset extension: %s (%s)", extension.c_str(),
                   type_diagnostic.c_str());
            if (observation.IsActive())
            {
                observation.Fail(MakeDiagnostic(observation.ID(), display_path,
                                                AssetLoadPhase::CacheLookup,
                                                "unsupported asset extension"));
            }
            return AssetID();
        }

        // Already loaded? Re-checked after loading too, so two concurrent
        // requests for the same file don't both register.
        auto find_cached = [this](AssetType type, const std::string &path) -> AssetID
        {
            const AssetCache *cache = FindCache(type);
            if (!cache)
            {
                return AssetID();
            }
            auto it = cache->path_index.find(Key(path));
            if (it == cache->path_index.end())
            {
                return AssetID();
            }
            return GetAsset(it->second) ? it->second : AssetID();
        };

        const auto cache_lookup_started = observation.IsActive()
                                              ? observation_state->Now()
                                              : std::chrono::steady_clock::time_point{};
        AssetID cached_id;
        {
            std::lock_guard<std::recursive_mutex> lock(state_mutex_);
            cached_id = find_cached(type, path);
        }
        if (cached_id.IsValid())
        {
            if (observation.IsActive())
            {
                AssetLoadTiming timing{};
                timing.cache_lookup_us = ElapsedMicroseconds(
                    cache_lookup_started, observation_state->Now());
                observation.SetTiming(timing);
                observation.Succeed(AssetLoadDisposition::CacheHit, cached_id);
            }
            return cached_id;
        }

        if (observation.IsActive())
        {
            AssetLoadTiming timing{};
            timing.cache_lookup_us = ElapsedMicroseconds(
                cache_lookup_started, observation_state->Now());
            observation.SetTiming(timing);
            AssetLoadSizeCost size_cost{};
            size_cost.source_file_bytes = ProbeSourceFileSize(path);
            observation.SetSizeCost(size_cost);
        }

        AssetLoaderConcurrency loader_concurrency =
            AssetLoaderConcurrency::Serialized;
        {
            std::lock_guard<std::recursive_mutex> lock(state_mutex_);
            if (const AssetTypeDescriptor *descriptor =
                    type_registry_.FindByType(type))
            {
                loader_concurrency = descriptor->concurrency;
            }
        }

        // Disk I/O + parse under an explicit loader policy. Shared stateless
        // product readers use bounded slots; legacy/custom readers use the
        // serialized mutex unless they opt in through their descriptor.
        AssetRegisterInfo register_info{};
        if (observation.IsActive())
        {
            observation.SetPhase(AssetLoadPhase::WaitingForLoader);
        }
        const auto queue_wait_started = observation.IsActive()
                                            ? std::chrono::steady_clock::now()
                                            : std::chrono::steady_clock::time_point{};
        std::chrono::steady_clock::time_point loader_acquired{};
        std::chrono::steady_clock::time_point source_load_started{};
        std::chrono::steady_clock::time_point source_load_finished{};
        bool loaded = false;
        bool parallel_slot_acquired = false;

        // Publish the source phase before taking the loader gate. Observation
        // publication must not occur while a shared loader gate is held.
        if (observation.IsActive())
        {
            observation.SetPhase(AssetLoadPhase::LoadSource);
        }
        try
        {
            std::unique_lock<std::mutex> serialized_lock(load_mutex_,
                                                         std::defer_lock);
            while (true)
            {
                if (loader_concurrency == AssetLoaderConcurrency::Parallel)
                {
                    parallel_slot_acquired = parallel_loader_slots_.try_acquire();
                }
                else
                {
                    if (serialized_lock.try_lock())
                    {
                        break;
                    }
                }
                if (parallel_slot_acquired || serialized_lock.owns_lock())
                {
                    break;
                }
                if (cancelled(AssetLoadPhase::WaitingForLoader))
                {
                    return AssetID();
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            loader_acquired = observation.IsActive()
                                  ? std::chrono::steady_clock::now()
                                  : std::chrono::steady_clock::time_point{};
            source_load_started = observation.IsActive()
                                      ? std::chrono::steady_clock::now()
                                      : std::chrono::steady_clock::time_point{};
            loaded = LoadByExtension(path, type, register_info);
            source_load_finished = observation.IsActive()
                                       ? std::chrono::steady_clock::now()
                                       : std::chrono::steady_clock::time_point{};
            if (parallel_slot_acquired)
            {
                parallel_loader_slots_.release();
                parallel_slot_acquired = false;
            }
        }
        catch (...)
        {
            if (parallel_slot_acquired)
            {
                parallel_loader_slots_.release();
                parallel_slot_acquired = false;
            }
            if (observation.IsActive())
            {
                source_load_finished = std::chrono::steady_clock::now();
                AssetLoadTiming timing{};
                timing.loader_queue_wait_us = ElapsedMicroseconds(
                    queue_wait_started, loader_acquired);
                timing.source_load_us = ElapsedMicroseconds(
                    source_load_started, source_load_finished);
                observation.SetTiming(timing);
                observation.Fail(MakeDiagnostic(observation.ID(), display_path,
                                                AssetLoadPhase::LoadSource,
                                                "loader threw an exception"));
            }
            throw;
        }

        if (cancelled(AssetLoadPhase::LoadSource))
        {
            return AssetID();
        }

        if (observation.IsActive())
        {
            AssetLoadTiming timing{};
            timing.loader_queue_wait_us = ElapsedMicroseconds(
                queue_wait_started, loader_acquired);
            timing.source_load_us = ElapsedMicroseconds(
                source_load_started, source_load_finished);
            observation.SetTiming(timing);
        }

        if (!loaded)
        {
            if (observation.IsActive())
            {
                observation.Fail(MakeDiagnostic(observation.ID(), display_path,
                                                AssetLoadPhase::LoadSource,
                                                "loader rejected the source"));
            }
            return AssetID();
        }

        if (!IsValidResource(register_info.resource))
        {
            if (observation.IsActive())
            {
                observation.SetPhase(AssetLoadPhase::LoadSource);
                observation.Fail(MakeDiagnostic(observation.ID(), display_path,
                                                AssetLoadPhase::LoadSource,
                                                "loader returned no resource"));
            }
            return AssetID();
        }

        if (register_info.type != type || !ValidateRegistration(register_info))
        {
            if (observation.IsActive())
            {
                observation.SetPhase(AssetLoadPhase::LoadSource);
                observation.Fail(MakeDiagnostic(observation.ID(), display_path,
                                                AssetLoadPhase::LoadSource,
                                                "loader returned a mismatched asset type"));
            }
            return AssetID();
        }

        if (observation.IsActive())
        {
            AssetLoadSizeCost size_cost{};
            size_cost.decoded_payload_bytes =
                MeasureDecodedPayload(*this, register_info);
            observation.SetSizeCost(size_cost);
        }

        if (observation.IsActive())
        {
            observation.SetPhase(AssetLoadPhase::ResolveDependencies);
            observation.SetKnownChildren(
                static_cast<uint32_t>(register_info.dependency_requests.size()));
        }

        // Loaders only declare dependencies. Resolve them after releasing the
        // shared loader lock; recursive LoadSync while it is held would
        // self-deadlock.
        const size_t declared_dependency_offset = register_info.dependencies.size();
        const auto dependency_wait_started = observation.IsActive()
                                                 ? observation_state->Now()
                                                 : std::chrono::steady_clock::time_point{};
        if (!register_info.dependency_requests.empty())
        {
            std::vector<AssetID> resolved_dependencies = std::move(register_info.dependencies);
            resolved_dependencies.reserve(resolved_dependencies.size() +
                                           register_info.dependency_requests.size());
            std::vector<std::future<AssetID>> dependency_futures;
            dependency_futures.reserve(register_info.dependency_requests.size());
            const std::optional<AssetLoadOperationID> dependency_parent =
                observation.IsActive()
                    ? std::optional<AssetLoadOperationID>(observation.ID())
                    : std::nullopt;
            for (const AssetRegisterInfo::DependencyRequest &request :
                 register_info.dependency_requests)
            {
                if (cancelled(AssetLoadPhase::ResolveDependencies))
                {
                    return AssetID();
                }
                try
                {
                    const std::string dependency_path = request.path;
                    dependency_futures.emplace_back(std::async(
                        std::launch::async,
                        [this, dependency_path, observation_state, dependency_parent]()
                        {
                            return LoadSyncInternal(dependency_path, observation_state,
                                                     dependency_parent, std::nullopt);
                        }));
                }
                catch (...)
                {
                    if (observation.IsActive())
                    {
                        observation.Fail(MakeDiagnostic(
                            observation.ID(), display_path,
                            AssetLoadPhase::ResolveDependencies,
                            "dependency scheduling threw an exception"));
                    }
                    throw;
                }
            }

            for (size_t index = 0; index < dependency_futures.size(); ++index)
            {
                const AssetRegisterInfo::DependencyRequest &request =
                    register_info.dependency_requests[index];
                AssetID dependency;
                try
                {
                    dependency = dependency_futures[index].get();
                }
                catch (...)
                {
                    observation.ChildCompleted();
                    if (observation.IsActive())
                    {
                        AssetLoadTiming timing{};
                        timing.dependency_wait_us = ElapsedMicroseconds(
                            dependency_wait_started, observation_state->Now());
                        observation.SetTiming(timing);
                        observation.Fail(MakeDiagnostic(
                            observation.ID(), display_path,
                            AssetLoadPhase::ResolveDependencies,
                            "dependency load threw an exception"));
                    }
                    throw;
                }
                observation.ChildCompleted();
                if (!dependency.IsValid() || dependency.type != request.expected_type)
                {
                    KP_LOG("AssetManagerLog", LOG_LEVEL_ERROR,
                           "Failed to resolve dependency %s for %s",
                           request.path.c_str(), path.c_str());
                    if (observation.IsActive())
                    {
                        AssetLoadTiming timing{};
                        timing.dependency_wait_us = ElapsedMicroseconds(
                            dependency_wait_started, observation_state->Now());
                        observation.SetTiming(timing);
                        observation.Fail(MakeDiagnostic(
                            observation.ID(), display_path,
                            AssetLoadPhase::ResolveDependencies,
                            "dependency failed"));
                    }
                    return AssetID();
                }
                resolved_dependencies.push_back(dependency);
            }
            register_info.dependencies = std::move(resolved_dependencies);
        }

        if (observation.IsActive())
        {
            AssetLoadTiming timing{};
            timing.dependency_wait_us = ElapsedMicroseconds(
                dependency_wait_started, observation_state->Now());
            observation.SetTiming(timing);
        }

        AssetID result;
        AssetLoadDisposition disposition = AssetLoadDisposition::LoadedAndRegistered;
        std::string registration_failure;
        const auto registration_started = observation.IsActive()
                                              ? observation_state->Now()
                                              : std::chrono::steady_clock::time_point{};
        if (observation.IsActive())
        {
            observation.SetPhase(AssetLoadPhase::Register);
        }
        if (cancelled(AssetLoadPhase::Register))
        {
            return AssetID();
        }
        try
        {
            std::lock_guard<std::recursive_mutex> lock(state_mutex_);
            if (AssetID cached = find_cached(type, path); cached.IsValid())
            {
                result = cached;
                disposition = AssetLoadDisposition::LoadedThenDeduplicated;
            }
            else
            {
                // A resolved dependency can be unregistered while this load is
                // resolving children. Revalidate immediately before installing
                // the parent edges.
                for (size_t index = 0; index < register_info.dependency_requests.size(); ++index)
                {
                    const size_t dependency_index = declared_dependency_offset + index;
                    if (dependency_index >= register_info.dependencies.size() ||
                        register_info.dependencies[dependency_index].type !=
                            register_info.dependency_requests[index].expected_type ||
                        !GetAsset(register_info.dependencies[dependency_index]))
                    {
                        registration_failure = "dependency disappeared before registration";
                        break;
                    }
                }
                if (registration_failure.empty())
                {
                    result = RegisterAsset(register_info);
                    if (result.IsValid())
                    {
                        Cache(type).path_index[Key(GetAsset(result)->GetPath())] = result;
                    }
                    else
                    {
                        registration_failure = "asset registration failed";
                    }
                }
            }
            register_info.dependency_requests.clear();
        }
        catch (...)
        {
            if (observation.IsActive())
            {
                AssetLoadTiming timing{};
                timing.registration_us = ElapsedMicroseconds(
                    registration_started, observation_state->Now());
                observation.SetTiming(timing);
                observation.Fail(MakeDiagnostic(observation.ID(), display_path,
                                                AssetLoadPhase::Register,
                                                "registration threw an exception"));
            }
            throw;
        }

        if (observation.IsActive())
        {
            AssetLoadTiming timing{};
            timing.registration_us = ElapsedMicroseconds(
                registration_started, observation_state->Now());
            observation.SetTiming(timing);
            if (!registration_failure.empty())
            {
                observation.Fail(MakeDiagnostic(observation.ID(), display_path,
                                                AssetLoadPhase::Register,
                                                registration_failure));
            }
            else
            {
                observation.Succeed(disposition, result);
            }
        }
        return result;
    }

    std::future<AssetID> AssetManager::LoadAsync(const std::string &path)
    {
        // Same pipeline as LoadSync, offloaded to a worker thread. Ordinary
        // concurrent roots share the in-flight result in LoadSync.
        // Note: destroying this future without get()/wait() blocks until the load
        // finishes (std::async semantics).
        return std::async(std::launch::async, [this, path]()
                          { return LoadSync(path); });
    }

    std::future<AssetID> AssetManager::LoadAsync(
        const std::string &path,
        AssetLoadSession session)
    {
        const std::shared_ptr<detail::AssetLoadSessionState> state = session.state_;
        std::string type_diagnostic;
        const AssetType type =
            ResolveAssetType(GetFileExtension(path), type_diagnostic);
        const std::string display_path = state ? DisplayPath(path) : std::string{};
        const AssetLoadOperationID reserved = state
                                                  ? state->BeginOperation(
                                                        display_path, type,
                                                        std::nullopt)
                                                  : 0;
        try
        {
            return std::async(
                std::launch::async,
                [this, path, state, reserved]()
                {
                    return LoadSyncInternal(
                        path, state, std::nullopt,
                        reserved == 0
                            ? std::nullopt
                            : std::optional<AssetLoadOperationID>(reserved));
                });
        }
        catch (...)
        {
            if (reserved != 0)
            {
                ObservedOperation observation(state, reserved);
                observation.Fail(MakeDiagnostic(
                    reserved, display_path, AssetLoadPhase::WaitingForLoader,
                    "async dispatch failed"));
            }
            throw;
        }
    }

    const AssetCache *AssetManager::FindCache(AssetType type) const
    {
        auto it = caches_.find(type);
        if (it == caches_.end())
        {
            return nullptr;
        }
        return &it->second;
    }

    AssetCache *AssetManager::FindCache(AssetType type)
    {
        auto it = caches_.find(type);
        if (it == caches_.end())
        {
            return nullptr;
        }
        return &it->second;
    }

    AssetCache &AssetManager::Cache(AssetType type)
    {
        return caches_[type];
    }

    bool AssetManager::ValidateRegistration(const AssetRegisterInfo &info) const
    {
        if (!IsValidResource(info.resource) || !IsAssetTypeValueInExtensionRange(info.type) ||
            info.resource->GetAssetType() != info.type ||
            type_registry_.FindByType(info.type) == nullptr)
        {
            return false;
        }
        return true;
    }

    AssetID AssetManager::RegisterAsset(AssetRegisterInfo &info)
    {
        if (!IsValidResource(info.resource))
        {
            return AssetID();
        }

        std::lock_guard<std::recursive_mutex> lock(state_mutex_);
        if (!ValidateRegistration(info))
        {
            return AssetID();
        }

        std::vector<AssetID> owned_child_ids;
        owned_child_ids.reserve(info.owned_children.size());
        const auto rollback_owned_children = [this, &owned_child_ids]() noexcept
        {
            for (auto it = owned_child_ids.rbegin(); it != owned_child_ids.rend(); ++it)
            {
                UnRegisterAsset(*it);
            }
            owned_child_ids.clear();
        };

        for (AssetOwnedChildInfo &child : info.owned_children)
        {
            if (!IsValidResource(child.resource))
            {
                rollback_owned_children();
                return AssetID();
            }

            AssetRegisterInfo child_info{};
            child_info.resource = std::move(child.resource);
            child_info.path = std::move(child.path);
            child_info.name = std::move(child.name);
            child_info.dependencies = std::move(child.dependencies);
            child_info.type = child.type;
            const AssetID child_id = RegisterAssetLocked(child_info, {});
            if (!child_id.IsValid())
            {
                rollback_owned_children();
                return AssetID();
            }
            owned_child_ids.push_back(child_id);
        }

        if (info.bind_owned_children)
        {
            try
            {
                info.bind_owned_children(owned_child_ids);
            }
            catch (...)
            {
                rollback_owned_children();
                return AssetID();
            }
        }

        // Inline children occupy the leading dependency slots. Native Model
        // material indices are authored against this stable layout.
        info.dependencies.insert(info.dependencies.begin(), owned_child_ids.begin(),
                                 owned_child_ids.end());
        const AssetID id = RegisterAssetLocked(info, owned_child_ids);
        if (!id.IsValid())
        {
            rollback_owned_children();
        }
        else
        {
            owned_child_ids.clear();
        }
        return id;
    }

    AssetID AssetManager::RegisterAssetLocked(AssetRegisterInfo &info,
                                              std::vector<AssetID> owned_children)
    {
        if (!ValidateRegistration(info))
        {
            return AssetID();
        }

        AssetType type = info.type;
        AssetCache &cache = Cache(type);
        AssetHandle handle = cache.handles.Create();

        if (handle.id == cache.assets.size())
        {
            cache.assets.emplace_back();
        }

        std::unique_ptr<Asset> asset = std::make_unique<Asset>();
        asset->resource = std::move(info.resource);
        asset->id.type = type;
        asset->id.id = handle.id;
        asset->id.generation = handle.generation;
        asset->abs_path = std::move(info.path);
        asset->name = std::move(info.name);
        asset->ref_assets = std::move(info.ref_assets);
        asset->dependencies = std::move(info.dependencies);
        asset->owned_children = std::move(owned_children);

        AssetID id(handle.id, handle.generation, type);
        cache.assets[handle.id] = std::move(asset);
        AddReferences(id, cache.assets[handle.id]->dependencies);

        return id;
    }

    Asset *AssetManager::GetAsset(const AssetID &id)
    {
        if (!id.IsValid())
        {
            return nullptr;
        }
        std::lock_guard<std::recursive_mutex> lock(state_mutex_);
        const AssetCache *cache = FindCache(id.type);
        if (!cache || id.id >= cache->assets.size())
        {
            return nullptr;
        }
        // Stale id (recycled slot) must resolve to null, never to the new occupant.
        if (!cache->handles.IsHandleValid(AssetHandle(id.id, id.generation)))
        {
            return nullptr;
        }
        return cache->assets[id.id].get();
    }

    std::size_t AssetManager::GetLiveAssetCount(AssetType type)
    {
        std::lock_guard<std::recursive_mutex> lock(state_mutex_);
        const AssetCache *cache = FindCache(type);
        if (cache == nullptr)
        {
            return 0;
        }
        return static_cast<std::size_t>(std::count_if(
            cache->assets.begin(), cache->assets.end(),
            [](const std::unique_ptr<Asset> &asset) { return asset != nullptr; }));
    }

    std::size_t AssetManager::GetTotalLiveAssetCount()
    {
        std::lock_guard<std::recursive_mutex> lock(state_mutex_);
        std::size_t count = 0;
        for (const auto &[type, cache] : caches_)
        {
            (void)type;
            count += static_cast<std::size_t>(std::count_if(
                cache.assets.begin(), cache.assets.end(),
                [](const std::unique_ptr<Asset> &asset) { return asset != nullptr; }));
        }
        return count;
    }

    AssetID AssetManager::ResolveDependency(const AssetID &owner, size_t dependency_index,
                                             AssetType expected_type)
    {
        if (!owner.IsValid() || expected_type == AssetType::Undefined)
        {
            return AssetID();
        }

        std::lock_guard<std::recursive_mutex> lock(state_mutex_);
        const AssetCache *cache = FindCache(owner.type);
        if (!cache || owner.id >= cache->assets.size() ||
            !cache->handles.IsHandleValid(AssetHandle(owner.id, owner.generation)) ||
            !cache->assets[owner.id])
        {
            return AssetID();
        }

        const std::vector<AssetID> &dependencies = cache->assets[owner.id]->dependencies;
        if (dependency_index >= dependencies.size())
        {
            return AssetID();
        }

        const AssetID dependency = dependencies[dependency_index];
        if (dependency.type != expected_type || !GetAsset(dependency))
        {
            return AssetID();
        }
        return dependency;
    }

    void AssetManager::UnRegisterAsset(const AssetID &id)
    {
        if (!id.IsValid())
        {
            return;
        }

        std::lock_guard<std::recursive_mutex> lock(state_mutex_);
        AssetCache *cache = FindCache(id.type);
        if (!cache || id.id >= cache->assets.size())
        {
            return;
        }
        // Stale id must not unregister the new occupant of a recycled slot.
        if (!cache->handles.IsHandleValid(AssetHandle(id.id, id.generation)))
        {
            return;
        }

        Asset *asset = cache->assets[id.id].get();
        if (!asset || !CanDelete(asset))
        {
            return;
        }

        const std::vector<AssetID> owned_children = asset->GetOwnedChildren();
        RemoveReferences(asset->GetID(), asset->GetDependencies());

        cache->path_index.erase(Key(asset->GetPath()));

        cache->assets[id.id].reset();
        cache->handles.Destroy(AssetHandle(id.id, id.generation));

        // Inline children have no independent path ownership. Retire them
        // only after the parent is gone; ordinary shared dependencies remain
        // governed by their own reference graph.
        for (auto it = owned_children.rbegin(); it != owned_children.rend(); ++it)
        {
            UnRegisterAsset(*it);
        }
    }

    bool AssetManager::CanDelete(const Asset *asset)
    {
        if (!asset)
            return true;

        if (!asset->GetRefs().empty())
        {
            KP_LOG("AssetManagerLog", LOG_LEVEL_DEBUG,
                   "Asset [%s, %llu] is still referenced by %zu assets",
                   asset->GetName().c_str(),
                   asset->GetID().Pack(),
                   asset->GetRefs().size());

            // Print who references it (very useful for debugging)
            for (const auto &ref_id : asset->GetRefs())
            {
                KP_LOG("AssetManagerLog", LOG_LEVEL_DEBUG,
                       "  Referenced by AssetID: %llu", ref_id.Pack());
            }

            return false;
        }

        return true;
    }

    void AssetManager::AddReferences(const AssetID &from, const std::vector<AssetID> &to_list)
    {
        std::lock_guard<std::recursive_mutex> lock(state_mutex_);

        for (const auto &to : to_list)
        {
            auto asset = GetAsset(to);
            if (!asset)
                continue;

            if (std::find(asset->ref_assets.begin(), asset->ref_assets.end(), from) == asset->ref_assets.end())
            {
                asset->ref_assets.push_back(from);
#ifdef DEBUG
                KP_LOG("AssetManagerLog", LOG_LEVEL_DEBUG, "asset[%s] ref %llu", asset->GetName().c_str(), from.Pack());
#endif
            }
        }
    }
    void AssetManager::RemoveReferences(const AssetID &from, const std::vector<AssetID> &to_list)
    {
        std::lock_guard<std::recursive_mutex> lock(state_mutex_);
        for (const auto &to_id : to_list)
        {
            Asset *target_asset = GetAsset(to_id);
            if (!target_asset)
            {
                continue;
            }

            auto &refs = target_asset->ref_assets;

            refs.erase(
                std::remove_if(refs.begin(), refs.end(), [&from](const AssetID &id)
                               { return id == from; }),
                refs.end());
#ifdef DEBUG
            KP_LOG("AssetManagerLog", LOG_LEVEL_DEBUG, "asset[%s, %llu] unref %llu", target_asset->GetName().c_str(), target_asset->GetID().Pack(), from.Pack());
#endif
        }
    }

    bool AssetManager::LoadByExtension(const std::string &path, AssetType type, AssetRegisterInfo &info)
    {
        const AssetTypeDescriptor *const descriptor =
            type_registry_.FindByExtension(GetFileExtension(path));
        if (descriptor == nullptr || descriptor->type != type || !descriptor->loader)
        {
            return false;
        }
        return descriptor->loader(path, info);
    }

    bool AssetManager::LoadBuiltInAsset(const std::string &path, AssetType type,
                                         AssetRegisterInfo &info)
    {
        if (type == AssetType::KPAT_Model)
        {
            if (GetFileExtension(path) == "model")
            {
                assert(native_model_loader_);
                return native_model_loader_->Load(path, ModelGeometryType::KPMG_Mesh, info);
            }
            if (!model_loader_)
            {
                KP_LOG("AssetManagerLog", LOG_LEVEL_ERROR,
                       "%s.disabled: foreign model runtime compatibility is disabled; import "
                       "the source to a native .model product: %s",
                       kForeignModelCompatibilityDiagnostic.data(), path.c_str());
                return false;
            }
            KP_LOG("AssetManagerLog", LOG_LEVEL_WARNING,
                   "%s.deprecated: direct foreign model runtime loading is transitional; "
                   "import the source to a native .model product: %s",
                   kForeignModelCompatibilityDiagnostic.data(), path.c_str());
            return model_loader_->Load(path, ModelGeometryType::KPMG_Mesh, info);
        }
        else if (type == AssetType::KPAT_Texture)
        {
            if (GetFileExtension(path) == "texture")
            {
                assert(native_texture_loader_);
                return native_texture_loader_->Load(path, info);
            }
            image_io::ImageDecodeResult decoded = image_io::DecodeImageFile(path);
            if (!decoded.result.success)
            {
                KP_LOG("AssetManagerLog", LOG_LEVEL_ERROR, "Failed to load image from %s: %s",
                       path.c_str(), decoded.result.diagnostic.c_str());
                return false;
            }

            std::shared_ptr<TextureResource> texture = std::make_shared<TextureResource>();
            texture->channel_count = 4;
            texture->data->semantic = data::ClassifyTextureSemantic(path);
            if (decoded.image.format == image_io::ImagePixelFormat::Rgba32Float)
            {
                *texture->data = ConvertHdrTexture(decoded.image);
                texture->data->semantic = data::ClassifyTextureSemantic(path);
            }
            else
            {
                texture->data->width = decoded.image.width;
                texture->data->height = decoded.image.height;
                texture->data->format = TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB;
                texture->data->pixels = std::move(decoded.image.pixels);
            }

            if (!data::GenerateTextureMipChain(*texture->data, texture->data->semantic))
            {
                KP_LOG("AssetManagerLog", LOG_LEVEL_ERROR,
                       "Failed to generate mip chain for %s", path.c_str());
                return false;
            }

            info.type = AssetType::KPAT_Texture;
            info.path = path;
            info.name = std::string(magic_enum::enum_name(info.type)) + ExtractNameFromPath(path);
            info.resource = std::move(texture);
            return true;
        }
        else if (type == AssetType::KPAT_ShaderProgram)
        {
            assert(shader_program_loader_);
            return shader_program_loader_->Load(path, info);
        }
        else if (type == AssetType::KPAT_Audio)
        {
            if (GetFileExtension(path) == "audio")
            {
                assert(native_audio_loader_);
                return native_audio_loader_->Load(path, info);
            }
            assert(audio_loader_);
            return audio_loader_->LoadFromFile(path, info);
        }
        else if (type == AssetType::KPAT_Material)
        {
            assert(material_loader_);
            return material_loader_->Load(path, info);
        }
        else if (type == AssetType::KPAT_RenderPipeline)
        {
            return LoadPipelineAsset(path, info);
        }
        else if (type == AssetType::KPAT_Level)
        {
            assert(level_loader_);
            return level_loader_->Load(path, info);
        }

        std::string name = std::string(magic_enum::enum_name(type));
        KP_LOG("AssetManagerLog", LOG_LEVEL_WARNING, "Failed to found suitable loader for Assettype: %s", name.c_str());
        return false;
    }

}
