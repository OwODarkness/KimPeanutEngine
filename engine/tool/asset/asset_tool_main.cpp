#include <cstdint>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "asset/asset_import_adapters.h"
#include "asset/cluster_geometry_import.h"
#include "asset/audio_import_service.h"
#include "asset/asset_import_registry.h"
#include "asset/material_promotion.h"
#include "asset/model_archive.h"
#include "asset/model_import_service.h"
#include "asset/native_model.h"
#include "asset/texture_importer.h"

#if defined(KPENGINE_ASSET_TOOL_HAS_LIVE2D)
#include "live2d_import.h"
#endif

#if defined(KPENGINE_ASSET_TOOL_HAS_PANEL)
#include "ascii_preview.h"
#include "panel.h"
#include "panel_glyph_import.h"
#include "utf8.h"
#endif

namespace
{
    std::filesystem::path PathFromUtf8(std::string_view value)
    {
        return std::filesystem::path{std::u8string{
            reinterpret_cast<const char8_t *>(value.data()), value.size()}};
    }

    struct CommandLine final
    {
        std::string command;
        std::map<std::string, std::string> options;
        std::set<std::string> flags;
    };

    void PrintUsage()
    {
        std::cout
            << "KimPeanutAssetTool\n"
            << "  cook-clusters --source <asset-relative-path> [--cache-root <path>] [--force] [--asset-root <path>]\n"
            << "  cook-clusters --native-product <model-path> [--cache-root <path>] [--force]\n"
            << "  import|reimport --source <asset-relative-path> [--importer <id>] "
               "[--subtitle <asset-relative-srt-vtt-or-lrc>] [--subtitle-language <tag>] "
               "[--compression <portable|bc>] [--bc-encoder <reference|rgbcx>] "
               "[--bc-quality <fast|balanced>] [--asset-root <path>] "
               "[--archive-root <path>] [--jobs <count>] "
               "[--memory-budget-mib <count>] [--writer-queue-depth <count>]\n"
#if defined(KPENGINE_ASSET_TOOL_HAS_LIVE2D)
            << "  import-live2d --source <asset-relative-path> --output <product-path> "
               "[--asset-root <path>] [--archive-root <path>]\n"
#endif
#if defined(KPENGINE_ASSET_TOOL_HAS_PANEL)
            << "  import-glyphs --font <path> --output <product-path> "
               "[--range <first-last>] [--face <index>] [--pixel-height <n>] "
               "[--baseline <row>] [--threshold <0-255>] [--preview <text>]\n"
#endif
            << "  cook-texture --source <asset-relative-path> [--semantic <generic|color|normal|packed|opacity>] "
               "[--compression <portable|bc>] [--bc-encoder <reference|rgbcx>] "
               "[--bc-quality <fast|balanced>] [--max-dimension <n>] [--asset-root <path>] "
               "[--archive-root <path>]\n"
            << "  reimport --source <asset-relative-path> [--clear-subtitle] "
               "[--subtitle <asset-relative-path>] [--subtitle-language <tag>] ...\n"
            << "  status --source <asset-relative-path> [--asset-root <path>] "
               "[--archive-root <path>]\n"
            << "  diagnostics --source <asset-relative-path> [--asset-root <path>] "
               "[--archive-root <path>]\n"
            << "  inspect --model <logical-model-key> [--asset-root <path>] "
               "[--archive-root <path>]\n"
            << "  integrity [--asset-root <path>] [--archive-root <path>]\n"
            << "  promote-material --model <logical-model-key> --slot <n> "
               "--output <asset-relative-material-path> [--asset-root <path>] "
               "[--archive-root <path>]\n";
    }

    CommandLine ParseArguments(int argc, char **argv)
    {
        if (argc < 2)
        {
            PrintUsage();
            throw std::invalid_argument("a command is required");
        }

        CommandLine result{argv[1], {}, {}};
        for (int index = 2; index < argc; ++index)
        {
            const std::string option{argv[index]};
            if (option == "--clear-subtitle" || (result.command == "cook-clusters" && option == "--force"))
            {
                if (!result.flags.emplace(option.substr(2)).second)
                    throw std::invalid_argument("duplicate option: " + option);
                continue;
            }
            if (option.rfind("--", 0) != 0 || index + 1 >= argc)
            {
                throw std::invalid_argument("expected an option followed by a value: " + option);
            }
            const std::string name = option.substr(2);
            if (!result.options.emplace(name, argv[++index]).second)
                throw std::invalid_argument("duplicate option: " + option);
        }
        return result;
    }

    std::string Option(const CommandLine &command, std::string_view name,
                       bool required = false)
    {
        const auto found = command.options.find(std::string{name});
        if (found != command.options.end())
        {
            return found->second;
        }
        if (required)
        {
            throw std::invalid_argument("missing --" + std::string{name});
        }
        return {};
    }

    bool HasFlag(const CommandLine &command, std::string_view name)
    {
        return command.flags.contains(std::string{name});
    }

    bool IsAudioPath(std::string_view path)
    {
        std::string extension = std::filesystem::path{std::string{path}}.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
        return extension == ".wav" || extension == ".mp3" || extension == ".flac";
    }

    std::filesystem::path AssetRoot(const CommandLine &command)
    {
        const std::string value = Option(command, "asset-root");
        return value.empty() ? std::filesystem::current_path() / "asset"
                             : PathFromUtf8(value);
    }

    std::vector<std::byte> ReadBytes(const std::filesystem::path &path)
    {
        std::ifstream stream(path, std::ios::binary | std::ios::ate);
        if (!stream)
        {
            throw std::runtime_error("failed to read file: " + path.string());
        }
        const std::streampos end = stream.tellg();
        if (end < 0)
        {
            throw std::runtime_error("failed to determine file size: " + path.string());
        }
        std::vector<std::byte> bytes(static_cast<std::size_t>(end));
        stream.seekg(0, std::ios::beg);
        if (!bytes.empty() &&
            !stream.read(reinterpret_cast<char *>(bytes.data()),
                         static_cast<std::streamsize>(bytes.size())))
        {
            throw std::runtime_error("failed to read file: " + path.string());
        }
        return bytes;
    }

    std::filesystem::path ArchiveRoot(const CommandLine &command,
                                      const std::filesystem::path &asset_root)
    {
        const std::string value = Option(command, "archive-root");
        return value.empty() ? (asset_root.filename() == "asset"
                                     ? asset_root.parent_path() / "content" / ".archive"
                                     : asset_root / "content" / ".archive")
                         : PathFromUtf8(value);
    }

    std::uint32_t Slot(const CommandLine &command)
    {
        const std::string value = Option(command, "slot", true);
        std::size_t consumed = 0;
        const unsigned long parsed = std::stoul(value, &consumed);
        if (consumed != value.size() || parsed > UINT32_MAX)
        {
            throw std::invalid_argument("--slot must be a non-negative 32-bit integer");
        }
        return static_cast<std::uint32_t>(parsed);
    }

    kpengine::data::TextureSemantic TextureSemantic(const CommandLine &command)
    {
        const std::string value = Option(command, "semantic");
        if (value.empty() || value == "generic") return kpengine::data::TextureSemantic::Generic;
        if (value == "color") return kpengine::data::TextureSemantic::Color;
        if (value == "normal") return kpengine::data::TextureSemantic::Normal;
        if (value == "packed") return kpengine::data::TextureSemantic::PackedLinear;
        if (value == "opacity") return kpengine::data::TextureSemantic::OpacityMask;
        throw std::invalid_argument("--semantic must be generic, color, normal, packed, or opacity");
    }

    std::uint32_t MaxDimension(const CommandLine &command)
    {
        const std::string value = Option(command, "max-dimension");
        if (value.empty()) return 2048;
        std::size_t consumed = 0;
        const unsigned long parsed = std::stoul(value, &consumed);
        if (consumed != value.size() || parsed == 0 || parsed > UINT32_MAX)
        {
            throw std::invalid_argument("--max-dimension must be a positive 32-bit integer");
        }
        return static_cast<std::uint32_t>(parsed);
    }

    std::uint32_t TextureWorkerCount(const CommandLine &command)
    {
        const std::string value = Option(command, "jobs");
        if (value.empty()) return 0;
        std::size_t consumed = 0;
        const unsigned long parsed = std::stoul(value, &consumed);
        if (consumed != value.size() || parsed > UINT32_MAX)
        {
            throw std::invalid_argument("--jobs must be a non-negative 32-bit integer");
        }
        return static_cast<std::uint32_t>(parsed);
    }

    std::uint64_t TextureMemoryBudgetBytes(const CommandLine &command)
    {
        const std::string value = Option(command, "memory-budget-mib");
        if (value.empty()) return 0;
        std::size_t consumed = 0;
        const unsigned long long parsed = std::stoull(value, &consumed);
        constexpr std::uint64_t kMiB = 1024ull * 1024ull;
        if (consumed != value.size() || parsed > UINT64_MAX / kMiB)
        {
            throw std::invalid_argument("--memory-budget-mib must fit in a 64-bit byte count");
        }
        return static_cast<std::uint64_t>(parsed) * kMiB;
    }

    std::uint32_t CompletionQueueCapacity(const CommandLine &command)
    {
        const std::string value = Option(command, "writer-queue-depth");
        if (value.empty()) return 2;
        std::size_t consumed = 0;
        const unsigned long parsed = std::stoul(value, &consumed);
        if (consumed != value.size() || parsed == 0 || parsed > UINT32_MAX)
        {
            throw std::invalid_argument("--writer-queue-depth must be a positive 32-bit integer");
        }
        return static_cast<std::uint32_t>(parsed);
    }

    kpengine::asset::TextureCompressionPolicy CompressionPolicy(const CommandLine &command)
    {
        const std::string value = Option(command, "compression");
        if (value.empty() || value == "portable")
        {
            return kpengine::asset::TextureCompressionPolicy::Portable;
        }
        if (value == "bc")
        {
            return kpengine::asset::TextureCompressionPolicy::PreferBlockCompression;
        }
        throw std::invalid_argument("--compression must be portable or bc");
    }

    kpengine::asset::TextureBcEncoder BcEncoder(const CommandLine &command)
    {
        const std::string value = Option(command, "bc-encoder");
        if (value.empty() || value == "reference")
        {
            return kpengine::asset::TextureBcEncoder::ReferenceV1;
        }
        if (value == "rgbcx")
        {
            return kpengine::asset::TextureBcEncoder::RgbcxV113;
        }
        throw std::invalid_argument("--bc-encoder must be reference or rgbcx");
    }

    kpengine::asset::TextureBcQuality BcQuality(const CommandLine &command)
    {
        const std::string value = Option(command, "bc-quality");
        if (value.empty() || value == "balanced")
        {
            return kpengine::asset::TextureBcQuality::Balanced;
        }
        if (value == "fast")
        {
            return kpengine::asset::TextureBcQuality::Fast;
        }
        throw std::invalid_argument("--bc-quality must be fast or balanced");
    }

    const char *BcEncoderName(kpengine::asset::TextureBcEncoder encoder)
    {
        switch (encoder)
        {
        case kpengine::asset::TextureBcEncoder::ReferenceV1: return "reference-v1";
        case kpengine::asset::TextureBcEncoder::RgbcxV113: return "rgbcx-v113";
        }
        return "unknown";
    }

    const char *BcQualityName(kpengine::asset::TextureBcQuality quality)
    {
        switch (quality)
        {
        case kpengine::asset::TextureBcQuality::Fast: return "fast";
        case kpengine::asset::TextureBcQuality::Balanced: return "balanced";
        }
        return "unknown";
    }

    const char *ProgressStageName(kpengine::asset::ModelImportProgressStage stage)
    {
        using Stage = kpengine::asset::ModelImportProgressStage;
        switch (stage)
        {
        case Stage::CheckingCache: return "cache";
        case Stage::DecodingSource: return "decode";
        case Stage::HashingDependencies: return "hash";
        case Stage::CookingTextures: return "cook";
        case Stage::SerializingProducts: return "serialize";
        case Stage::PublishingProducts: return "publish";
        case Stage::UpdatingArchive: return "archive";
        case Stage::Complete: return "done";
        }
        return "unknown";
    }

    const char *MetricStageName(kpengine::asset::ModelImportMetricStage stage)
    {
        using Stage = kpengine::asset::ModelImportMetricStage;
        switch (stage)
        {
        case Stage::CacheProbe: return "cache_probe";
        case Stage::SourceDecode: return "source_decode";
        case Stage::DependencyHash: return "dependency_hash";
        case Stage::TextureCook: return "texture_cook";
        case Stage::ProductSerialize: return "product_serialize";
        case Stage::ProductValidate: return "product_validate";
        case Stage::ProductHash: return "product_hash";
        case Stage::StagingWrite: return "staging_write";
        case Stage::Publication: return "publication";
        case Stage::ArchiveCommit: return "archive_commit";
        case Stage::Count: break;
        }
        return "unknown";
    }

    void PrintImportMetrics(const kpengine::asset::ModelImportMetrics &metrics)
    {
        std::cout << "metrics:\n"
                  << "  cache_hit: " << (metrics.cache_hit ? "true" : "false") << '\n'
                  << "  total_seconds: " << std::fixed << std::setprecision(6)
                  << metrics.total_seconds << '\n';
        for (std::size_t index = 0;
             index < static_cast<std::size_t>(kpengine::asset::ModelImportMetricStage::Count);
             ++index)
        {
            const auto stage = static_cast<kpengine::asset::ModelImportMetricStage>(index);
            std::cout << "  " << MetricStageName(stage) << "_seconds: "
                      << metrics.stage_seconds[index] << '\n';
        }
        std::cout << "  process_cpu_seconds: " << metrics.process_cpu_seconds << '\n'
                  << "  logical_processor_count: " << metrics.logical_processor_count << '\n'
                  << "  texture_worker_count: " << metrics.texture_worker_count << '\n'
                  << "  completion_queue_capacity: " << metrics.completion_queue_capacity << '\n'
                  << "  bc_encoder: " << BcEncoderName(metrics.bc_encoder) << '\n'
                  << "  bc_quality: " << BcQualityName(metrics.bc_quality) << '\n'
                  << "  texture_memory_budget_bytes: " << metrics.texture_memory_budget_bytes << '\n'
                  << "  cpu_utilization_percent: " << metrics.cpu_utilization_percent << '\n'
                  << "  storage_write_megabytes_per_second: "
                  << metrics.storage_write_megabytes_per_second << '\n'
                  << "  source_image_count: " << metrics.source_image_count << '\n'
                  << "  requested_texture_bindings: " << metrics.requested_texture_bindings << '\n'
                  << "  unique_cook_keys: " << metrics.unique_cook_keys << '\n'
                  << "  texture_decode_count: " << metrics.texture_decode_count << '\n'
                  << "  texture_prepare_count: " << metrics.texture_prepare_count << '\n'
                  << "  texture_cook_count: " << metrics.texture_cook_count << '\n'
                  << "  portable_encode_count: " << metrics.portable_encode_count << '\n'
                  << "  block_encode_count: " << metrics.block_encode_count << '\n'
                  << "  bc3_block_count: " << metrics.bc_encoding.bc3.block_count << '\n'
                  << "  bc3_source_megapixels: " << metrics.bc_encoding.bc3.source_megapixels << '\n'
                  << "  bc3_encode_seconds: " << metrics.bc_encoding.bc3.encode_seconds << '\n'
                  << "  bc3_megapixels_per_second: "
                  << (metrics.bc_encoding.bc3.encode_seconds > 0.0
                          ? metrics.bc_encoding.bc3.source_megapixels /
                                metrics.bc_encoding.bc3.encode_seconds
                          : 0.0)
                  << '\n'
                  << "  bc4_block_count: " << metrics.bc_encoding.bc4.block_count << '\n'
                  << "  bc4_source_megapixels: " << metrics.bc_encoding.bc4.source_megapixels << '\n'
                  << "  bc4_encode_seconds: " << metrics.bc_encoding.bc4.encode_seconds << '\n'
                  << "  bc4_megapixels_per_second: "
                  << (metrics.bc_encoding.bc4.encode_seconds > 0.0
                          ? metrics.bc_encoding.bc4.source_megapixels /
                                metrics.bc_encoding.bc4.encode_seconds
                          : 0.0)
                  << '\n'
                  << "  bc5_block_count: " << metrics.bc_encoding.bc5.block_count << '\n'
                  << "  bc5_source_megapixels: " << metrics.bc_encoding.bc5.source_megapixels << '\n'
                  << "  bc5_encode_seconds: " << metrics.bc_encoding.bc5.encode_seconds << '\n'
                  << "  bc5_megapixels_per_second: "
                  << (metrics.bc_encoding.bc5.encode_seconds > 0.0
                          ? metrics.bc_encoding.bc5.source_megapixels /
                                metrics.bc_encoding.bc5.encode_seconds
                          : 0.0)
                  << '\n'
                  << "  unique_texture_product_count: " << metrics.unique_texture_product_count << '\n'
                  << "  texture_product_bytes: " << metrics.texture_product_bytes << '\n'
                  << "  cache_hit_count: " << metrics.cache_hit_count << '\n'
                  << "  product_count: " << metrics.product_count << '\n'
                  << "  product_write_count: " << metrics.product_write_count << '\n'
                  << "  cache_probe_dependency_count: " << metrics.cache_probe_dependency_count << '\n'
                  << "  cache_probe_product_metadata_count: "
                  << metrics.cache_probe_product_metadata_count << '\n'
                  << "  source_bytes_read: " << metrics.source_bytes_read << '\n'
                  << "  product_bytes_read: " << metrics.product_bytes_read << '\n'
                  << "  bytes_written: " << metrics.bytes_written << '\n'
                  << "  peak_working_set_bytes: " << metrics.peak_working_set_bytes << '\n'
                  << "  peak_reserved_bytes: " << metrics.peak_reserved_bytes
                  << (metrics.has_memory_budget ? "\n" : " (not budgeted)\n")
                  << "  current_reserved_bytes: " << metrics.current_reserved_bytes << '\n'
                  << "  estimated_texture_bytes: " << metrics.estimated_texture_bytes << '\n'
                  << "  actual_texture_bytes: " << metrics.actual_texture_bytes << '\n'
                  << "  oversized_job_count: " << metrics.oversized_job_count << '\n'
                  << "  memory_estimate_correction_count: "
                  << metrics.memory_estimate_correction_count << '\n'
                  << "  completed_texture_jobs: " << metrics.completed_texture_jobs << '\n'
                  << "  total_texture_jobs: " << metrics.total_texture_jobs << '\n'
                  << "  peak_completion_queue_size: " << metrics.peak_completion_queue_size << '\n'
                  << "  worker_memory_wait_seconds: " << metrics.worker_memory_wait_seconds << '\n'
                  << "  worker_queue_wait_seconds: " << metrics.worker_queue_wait_seconds << '\n'
                  << "  coordinator_wait_seconds: " << metrics.coordinator_wait_seconds << '\n'
                  << "  peak_active_jobs: " << metrics.peak_active_jobs << '\n';
    }

    class ProgressReporter final
    {
    public:
        ProgressReporter() : started_(std::chrono::steady_clock::now())
        {
        }

        void Report(const kpengine::asset::ModelImportProgress &progress) const
        {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started_);
            std::cout << '[' << std::fixed << std::setprecision(1)
                      << (static_cast<double>(elapsed.count()) / 1000.0) << "s] "
                      << ProgressStageName(progress.stage);
            if (progress.total != 0)
            {
                std::cout << " [" << progress.completed << '/' << progress.total << ']';
            }
            std::cout << ' ' << progress.message << '\n' << std::flush;
        }

    private:
        std::chrono::steady_clock::time_point started_;
    };

    void PrintSnapshot(const kpengine::asset::SourceArchiveSnapshot &snapshot)
    {
        std::cout << "source: " << snapshot.source.normalized_path << '\n'
                  << "status: " << static_cast<int>(snapshot.source.status) << '\n'
                  << "package_hash: " << snapshot.source.package_hash.ToHex() << '\n'
                  << "products: " << snapshot.products.size() << '\n'
                  << "material_overrides: " << snapshot.material_overrides.size() << '\n';
        for (const kpengine::asset::SourceProductRecord &product : snapshot.source_products)
        {
            std::cout << "product: " << product.content_hash.ToHex()
                      << " type=" << static_cast<int>(product.asset_type)
                      << " slot=" << product.slot << '\n';
        }
    }

#if defined(KPENGINE_ASSET_TOOL_HAS_LIVE2D)
    void WriteBytes(const std::filesystem::path &path,
                    const std::vector<std::byte> &bytes)
    {
        if (!path.parent_path().empty())
        {
            std::filesystem::create_directories(path.parent_path());
        }
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        if (!stream)
        {
            throw std::runtime_error("failed to open file for writing: " + path.string());
        }
        if (!bytes.empty())
        {
            stream.write(reinterpret_cast<const char *>(bytes.data()),
                         static_cast<std::streamsize>(bytes.size()));
        }
        if (!stream)
        {
            throw std::runtime_error("failed to write file: " + path.string());
        }
    }

    bool WriteNewProduct(const std::filesystem::path &path,
                         const std::vector<std::byte> &bytes)
    {
        if (std::filesystem::exists(path))
        {
            if (ReadBytes(path) != bytes)
            {
                throw std::runtime_error("immutable product collision: " + path.string());
            }
            return false;
        }

        const auto unique_id = std::chrono::steady_clock::now().time_since_epoch().count();
        std::filesystem::path temporary = path;
        temporary += ".tmp." + std::to_string(unique_id);
        try
        {
            WriteBytes(temporary, bytes);
            std::error_code error;
            std::filesystem::rename(temporary, path, error);
            if (error)
            {
                throw std::runtime_error("failed to publish product " + path.string() + ": " +
                                         error.message());
            }
        }
        catch (...)
        {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw;
        }
        return true;
    }

    void RemoveFiles(const std::vector<std::filesystem::path> &paths) noexcept
    {
        for (auto path = paths.rbegin(); path != paths.rend(); ++path)
        {
            std::error_code ignored;
            std::filesystem::remove(*path, ignored);
        }
    }

    std::filesystem::path Live2DArchiveRoot(const CommandLine &command,
                                            const std::filesystem::path &output)
    {
        const auto output_parent =
            std::filesystem::absolute(output.parent_path()).lexically_normal();
        const auto archive = Option(command, "archive-root").empty()
                                 ? output_parent / ".archive"
                                 : std::filesystem::path{Option(command, "archive-root")};
        const auto normalized_archive = std::filesystem::absolute(archive).lexically_normal();
        if (normalized_archive.filename() != ".archive" ||
            normalized_archive.parent_path() != output_parent)
        {
            throw std::invalid_argument(
                "Live2D --archive-root must be the .archive directory beside --output");
        }
        return normalized_archive;
    }

    int RunLive2DImport(const CommandLine &command,
                        const std::filesystem::path &asset_root)
    {
        const std::filesystem::path output = Option(command, "output", true);
        if (output.extension() != ".live2d")
        {
            throw std::invalid_argument("Live2D --output must have a .live2d extension");
        }
        const std::filesystem::path archive_root = Live2DArchiveRoot(command, output);
        const std::filesystem::path stage_root =
            output.parent_path() /
            (".live2d-import-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        const std::filesystem::path stage_archive = stage_root / ".archive";
        std::vector<std::filesystem::path> created_files;
        bool created_product = false;

        try
        {
            kpengine::asset::ImportProviderRegistry registry{};
            std::string diagnostic;
            if (!kpengine::live2d::RegisterLive2DImporters(registry, diagnostic) ||
                !registry.Seal(diagnostic))
            {
                throw std::runtime_error("failed to initialize Live2D import provider: " +
                                         diagnostic);
            }

            kpengine::asset::ImportProviderRequest request{};
            request.asset_root = asset_root;
            request.archive_root = stage_archive;
            const std::string source_option = Option(command, "source", true);
            request.source_path = PathFromUtf8(source_option);
            const kpengine::asset::ImportProviderResult provider_result =
                registry.Execute(request, "live2d", diagnostic);
            if (provider_result.product == nullptr)
            {
                const std::string message = provider_result.diagnostic.empty()
                                                ? diagnostic
                                                : provider_result.diagnostic;
                throw std::runtime_error("Live2D import failed: " + message);
            }
            const auto result_product =
                std::dynamic_pointer_cast<kpengine::asset::TypedImportProduct<
                    kpengine::live2d::Live2DImportProduct,
                    kpengine::asset::ImportProviderKind::Custom>>(provider_result.product);
            if (result_product == nullptr)
            {
                throw std::runtime_error("Live2D provider returned an invalid result type");
            }

            const auto &product = result_product->value;
            if (std::filesystem::exists(output) && ReadBytes(output) != product.product_bytes)
            {
                throw std::runtime_error("immutable product collision: " + output.string());
            }

            std::vector<std::pair<std::filesystem::path, std::filesystem::path>> staged_files;
            if (std::filesystem::exists(stage_archive))
            {
                for (const auto &entry :
                     std::filesystem::recursive_directory_iterator(stage_archive))
                {
                    if (!entry.is_regular_file()) continue;
                    const auto relative = std::filesystem::relative(entry.path(), stage_archive);
                    staged_files.emplace_back(entry.path(), archive_root / relative);
                    if (std::filesystem::exists(staged_files.back().second) &&
                        ReadBytes(staged_files.back().second) != ReadBytes(entry.path()))
                    {
                        throw std::runtime_error("immutable product collision: " +
                                                 staged_files.back().second.string());
                    }
                }
            }

            for (const auto &[source, destination] : staged_files)
            {
                if (std::filesystem::exists(destination)) continue;
                if (!destination.parent_path().empty())
                {
                    std::filesystem::create_directories(destination.parent_path());
                }
                std::error_code error;
                std::filesystem::copy_file(source, destination,
                                            std::filesystem::copy_options::none, error);
                if (error)
                {
                    throw std::runtime_error("failed to publish texture product " +
                                             destination.string() + ": " + error.message());
                }
                created_files.push_back(destination);
            }

            created_product = WriteNewProduct(output, product.product_bytes);
            std::error_code ignored;
            std::filesystem::remove_all(stage_root, ignored);
            std::cout << "Imported\n"
                      << "source: " << request.source_path.string() << '\n'
                      << "product: " << output.string() << '\n'
                      << "archive: " << archive_root.string() << '\n'
                      << "textures: " << product.product.textures.size() << '\n';
            return 0;
        }
        catch (...)
        {
            RemoveFiles(created_files);
            if (created_product)
            {
                std::error_code ignored;
                std::filesystem::remove(output, ignored);
            }
            std::error_code ignored;
            std::filesystem::remove_all(stage_root, ignored);
            throw;
        }
    }
#endif

#if defined(KPENGINE_ASSET_TOOL_HAS_PANEL)
    // ASCII through CJK Ext-A, which is the range the panel is expected to
    // display. Gaps inside it bake blank rather than shrinking the product.
    constexpr std::uint32_t kDefaultGlyphFirstCodepoint = 0x20u;
    constexpr std::uint32_t kDefaultGlyphLastCodepoint = 0x9FFFu;

    std::uint32_t ParseCodepoint(const std::string &text)
    {
        std::size_t consumed = 0u;
        unsigned long parsed = 0ul;
        try
        {
            parsed = std::stoul(text, &consumed, 0);
        }
        catch (const std::exception &)
        {
            throw std::invalid_argument("invalid codepoint: " + text);
        }
        if (consumed != text.size() || parsed > 0x10FFFFul)
        {
            throw std::invalid_argument("invalid codepoint: " + text);
        }
        return static_cast<std::uint32_t>(parsed);
    }

    void ApplyGlyphRange(const std::string &text,
                         kpengine::panel::GlyphBakeRequest &request)
    {
        if (text.empty())
        {
            request.first_codepoint = kDefaultGlyphFirstCodepoint;
            request.last_codepoint = kDefaultGlyphLastCodepoint;
            return;
        }
        const std::size_t dash = text.find('-');
        if (dash == std::string::npos)
        {
            request.first_codepoint = ParseCodepoint(text);
            request.last_codepoint = request.first_codepoint;
            return;
        }
        request.first_codepoint = ParseCodepoint(text.substr(0u, dash));
        request.last_codepoint = ParseCodepoint(text.substr(dash + 1u));
    }

    // The only way to inspect a baked glyph before the render stage exists. The
    // panel is sized to the text so the art stays readable in a terminal.
    void PrintGlyphPreview(const std::string &text,
                           const kpengine::panel::GlyphSet &glyphs)
    {
        std::uint32_t dots = 0u;
        for (const char32_t codepoint : kpengine::panel::DecodeUtf8(text))
        {
            dots += glyphs.Find(static_cast<std::uint32_t>(codepoint)).advance;
        }

        const std::uint32_t columns =
            dots == 0u ? 1u
                       : (dots + kpengine::panel::kGlyphColumns - 1u) /
                             kpengine::panel::kGlyphColumns;
        kpengine::panel::Panel panel{columns, 1u};
        panel.SetText(0u, text);

        std::cout << kpengine::panel::ToAsciiArt(panel.Rebuild(glyphs));
    }

    int RunGlyphImport(const CommandLine &command)
    {
        kpengine::panel::GlyphBakeRequest request{};
        request.font_path = Option(command, "font", true);
        const std::filesystem::path output = Option(command, "output", true);

        ApplyGlyphRange(Option(command, "range"), request);

        const std::string face = Option(command, "face");
        if (!face.empty())
        {
            request.face_index = ParseCodepoint(face);
        }
        const std::string pixel_height = Option(command, "pixel-height");
        if (!pixel_height.empty())
        {
            request.pixel_height = ParseCodepoint(pixel_height);
        }
        const std::string baseline = Option(command, "baseline");
        if (!baseline.empty())
        {
            request.baseline_row = static_cast<std::int32_t>(ParseCodepoint(baseline));
        }
        const std::string threshold = Option(command, "threshold");
        if (!threshold.empty())
        {
            const std::uint32_t value = ParseCodepoint(threshold);
            if (value > 255u)
            {
                throw std::invalid_argument("--threshold must be in 0..255");
            }
            request.coverage_threshold = static_cast<std::uint8_t>(value);
        }

        const kpengine::panel::GlyphBakeResult result =
            kpengine::panel::BakeGlyphProduct(request);
        kpengine::panel::WritePanelGlyphProduct(result.product, output);

        std::cout << "import-glyphs: " << result.product.glyphs.size()
                  << " glyphs [" << request.first_codepoint << ".."
                  << request.last_codepoint << "] from '" << request.font_path.string()
                  << "' face " << request.face_index << "\n"
                  << "  baseline row " << result.baseline_row << "\n"
                  << "  glyphs with ink clipped by the cell: "
                  << result.clipped_glyphs << "\n"
                  << "  halfwidth glyphs clipped to 8 dots: "
                  << result.clipped_halfwidth_glyphs << "\n"
                  << "  wrote " << output.string() << "\n";

        const std::string preview = Option(command, "preview");
        if (!preview.empty())
        {
            PrintGlyphPreview(preview, kpengine::panel::ToGlyphSet(result.product));
        }
        return 0;
    }
#endif

    int RunClusterCook(const CommandLine &command)
    {
        const auto root = AssetRoot(command);
        const auto cache_option = Option(command, "cache-root");
        const auto cache = cache_option.empty() ? root.parent_path() / "save/cluster_geometry" : PathFromUtf8(cache_option);
        kpengine::asset::ClusterImportReport report;
        const auto native = Option(command, "native-product");
        if (!native.empty())
        {
            auto decoded = kpengine::asset::DeserializeNativeModel(ReadBytes(PathFromUtf8(native)));
            kpengine::data::MeshData mesh;
            mesh.vertices = std::move(decoded.data.vertices); mesh.indices = std::move(decoded.data.indices);
            mesh.sections = std::move(decoded.data.sections);
            report = kpengine::asset::CookClusterMeshCached(mesh, {}, cache, {}, HasFlag(command,"force"));
        }
        else
        {
            const auto relative = kpengine::asset::NormalizeAssetRelativePath(Option(command, "source", true));
            report = kpengine::asset::CookClusterSource(root / PathFromUtf8(relative), cache, {}, HasFlag(command,"force"));
        }
        std::cout << "cache_key=" << report.cache_key.ToHex() << "\nproduct=" << report.product_path.string()
                  << "\ncache_hit=" << report.cache_hit << "\nsource_geometry_bytes=" << report.source_bytes
                  << "\nsource_file_bytes=" << report.source_file_bytes
                  << "\nproduct_bytes=" << report.product_bytes << "\nsource_vertices=" << report.source_vertices
                  << "\nsource_triangles=" << report.source_triangles << "\nclusters=" << report.clusters
                  << "\ngroups=" << report.groups << "\nnodes=" << report.nodes << "\nlevels=" << report.levels
                  << "\nterminal_groups=" << report.terminal_groups << "\ncook_seconds=" << report.cook_seconds
                  << "\npeak_process_working_set_bytes=" << report.peak_working_set_bytes << '\n';
        return 0;
    }

    int Run(const CommandLine &command)
    {
        if (HasFlag(command, "clear-subtitle") && command.command != "reimport")
            throw std::invalid_argument("--clear-subtitle is valid only on reimport");
        if (command.command == "cook-clusters") return RunClusterCook(command);
        if (command.command != "import" && command.command != "reimport" &&
            (command.options.contains("subtitle") ||
             command.options.contains("subtitle-language")))
            throw std::invalid_argument("subtitle options are valid only on import or reimport");
        if (command.command == "help" || command.command == "--help")
        {
            PrintUsage();
            return 0;
        }
        const std::filesystem::path asset_root = AssetRoot(command);
        const std::filesystem::path archive_root = ArchiveRoot(command, asset_root);

#if defined(KPENGINE_ASSET_TOOL_HAS_LIVE2D)
        if (command.command == "import-live2d")
        {
            return RunLive2DImport(command, asset_root);
        }
#endif

#if defined(KPENGINE_ASSET_TOOL_HAS_PANEL)
        if (command.command == "import-glyphs")
        {
            return RunGlyphImport(command);
        }
#endif

        if (command.command == "import" || command.command == "reimport")
        {
            kpengine::asset::ModelImportService service{};
            kpengine::asset::ImportProviderRegistry registry{};
            std::string diagnostic;
            kpengine::asset::ModelImportSettings model_settings{};
            model_settings.texture_settings.compression = CompressionPolicy(command);
            model_settings.texture_settings.bc_encoder = BcEncoder(command);
            model_settings.texture_settings.bc_quality = BcQuality(command);
            kpengine::asset::ModelImportExecutionPolicy execution{};
            execution.texture_worker_count = TextureWorkerCount(command);
            execution.texture_memory_budget_bytes = TextureMemoryBudgetBytes(command);
            execution.completion_queue_capacity = CompletionQueueCapacity(command);
            const ProgressReporter progress_reporter{};
            if (!kpengine::asset::RegisterModelImportProvider(
                    registry, service, model_settings, diagnostic,
                    [&progress_reporter](const kpengine::asset::ModelImportProgress &progress)
                    {
                        progress_reporter.Report(progress);
                    }, execution) ||
                !kpengine::asset::RegisterAudioImportProvider(registry, diagnostic) ||
                !registry.Seal(diagnostic))
            {
                throw std::runtime_error("failed to initialize model import providers: " + diagnostic);
            }
            kpengine::asset::ImportProviderRequest request{};
            request.asset_root = asset_root;
            request.archive_root = archive_root;
            request.content_root = archive_root.parent_path();
            request.source_path = PathFromUtf8(Option(command, "source", true));
            request.reimport = command.command == "reimport";
            request.clear_subtitle = HasFlag(command, "clear-subtitle");
            const std::string subtitle = Option(command, "subtitle");
            const std::string subtitle_language = Option(command, "subtitle-language");
            if (request.clear_subtitle && (!request.reimport || !subtitle.empty() ||
                                           !subtitle_language.empty()))
                throw std::invalid_argument(
                    "--clear-subtitle is valid only on reimport and conflicts with subtitle options");
            if (subtitle_language.empty() && !subtitle.empty())
                request.audio_options = kpengine::asset::AudioImportOptions{
                    PathFromUtf8(subtitle), "und"};
            else if (!subtitle.empty())
                request.audio_options = kpengine::asset::AudioImportOptions{
                    PathFromUtf8(subtitle),
                    subtitle_language};
            else if (!subtitle_language.empty())
                throw std::invalid_argument("--subtitle-language requires --subtitle");
            if ((request.audio_options.has_value() || request.clear_subtitle) &&
                (Option(command, "importer") != "audio" &&
                 !IsAudioPath(Option(command, "source", true))))
                throw std::invalid_argument("subtitle options require an audio source");
            const kpengine::asset::ImportProviderResult provider_result =
                registry.Execute(request, Option(command, "importer"), diagnostic);
            if (provider_result.provider_id == "audio")
            {
                if (provider_result.product == nullptr)
                    throw std::runtime_error("audio import provider failed: " + diagnostic);
                const auto result_product = std::dynamic_pointer_cast<
                    kpengine::asset::TypedImportProduct<kpengine::asset::AudioImportSummary,
                        kpengine::asset::ImportProviderKind::Audio>>(provider_result.product);
                if (result_product == nullptr)
                    throw std::runtime_error("audio provider returned an invalid result type");
                const auto &audio = result_product->value;
                std::cout << (audio.up_to_date ? "UpToDate\n" : "Imported\n")
                          << "source: " << audio.normalized_source_path << '\n'
                          << "product: " << audio.product_path.string() << '\n'
                          << "hash: " << audio.product_hash.ToHex() << '\n'
                          << "content_id: " << audio.content_id << '\n'
                          << "content_metadata: " << audio.content_metadata_path.string() << '\n';
                if (!audio.up_to_date)
                    std::cout << "duration_frames: " << audio.duration_frames << '\n'
                              << "waveform_buckets: " << audio.waveform_buckets << '\n'
                              << "subtitle_cues: " << audio.subtitle_cues << '\n';
                return 0;
            }
            if (request.audio_options.has_value())
                throw std::invalid_argument("--subtitle options require an audio source");
            if (provider_result.product == nullptr)
            {
                throw std::runtime_error("model import provider failed: " + diagnostic);
            }
            const auto result_product =
                std::dynamic_pointer_cast<kpengine::asset::TypedImportProduct<
                    kpengine::asset::ModelImportResult,
                    kpengine::asset::ImportProviderKind::Model>>(provider_result.product);
            if (result_product == nullptr)
            {
                throw std::runtime_error("model import provider returned an invalid result type");
            }
            const kpengine::asset::ModelImportResult &result = result_product->value;
            std::cout << (result.status == kpengine::asset::ModelImportStatus::UpToDate
                              ? "UpToDate"
                              : "Imported")
                      << '\n'
                      << "source: " << result.normalized_source_path << '\n'
                      << "model: " << result.model_path.string() << '\n'
                      << "model_hash: " << result.model_hash.ToHex() << '\n'
                      << "materials: " << result.material_hashes.size() << '\n'
                      << "textures: " << result.texture_hashes.size() << '\n';
            PrintImportMetrics(result.metrics);
            return 0;
        }

        if (command.command == "cook-texture")
        {
            kpengine::asset::ImportProviderRegistry registry{};
            std::string diagnostic;
            kpengine::asset::TextureCookSettings settings{};
            settings.semantic = TextureSemantic(command);
            settings.max_dimension = MaxDimension(command);
            settings.compression = CompressionPolicy(command);
            settings.bc_encoder = BcEncoder(command);
            settings.bc_quality = BcQuality(command);
            if (!kpengine::asset::RegisterTextureImportProvider(registry, settings, diagnostic) ||
                !registry.Seal(diagnostic))
            {
                throw std::runtime_error("failed to initialize texture import providers: " + diagnostic);
            }
            const std::filesystem::path source = asset_root / Option(command, "source", true);
            const ProgressReporter progress_reporter{};
            progress_reporter.Report({kpengine::asset::ModelImportProgressStage::DecodingSource,
                                       "decoding " + source.string(), 0, 0});
            kpengine::asset::ImportProviderRequest request{};
            request.asset_root = asset_root;
            request.archive_root = archive_root;
            request.source_path = Option(command, "source", true);
            const kpengine::asset::ImportProviderResult provider_result =
                registry.Execute(request, Option(command, "importer"), diagnostic);
            const auto result_product =
                std::dynamic_pointer_cast<kpengine::asset::TypedImportProduct<
                    kpengine::asset::CookedTexture,
                    kpengine::asset::ImportProviderKind::Texture>>(provider_result.product);
            if (result_product == nullptr)
            {
                throw std::runtime_error("texture import provider failed: " + diagnostic);
            }
            const kpengine::asset::CookedTexture &cooked = result_product->value;
            progress_reporter.Report({kpengine::asset::ModelImportProgressStage::PublishingProducts,
                                       "publishing native texture product", 1, 1});
            const auto product_path = archive_root / kpengine::asset::ProductRelativePath(
                kpengine::asset::ArchiveProductType::Texture, cooked.product_hash, "texture");
            std::cout << "Cooked\n"
                      << "source: " << source.string() << '\n'
                      << "product: " << product_path.string() << '\n'
                      << "hash: " << cooked.product_hash.ToHex() << '\n'
                      << "extent: " << cooked.data.width << 'x' << cooked.data.height << '\n'
                      << "mips: " << cooked.data.GetMipLevelCount() << '\n';
            return 0;
        }

        if (command.command == "promote-material")
        {
            kpengine::asset::MaterialPromotionRequest request{};
            request.asset_root = asset_root;
            request.archive_root = archive_root;
            request.logical_model_path = Option(command, "model", true);
            request.material_slot = Slot(command);
            request.authored_material_path = Option(command, "output", true);
            const auto result = kpengine::asset::PromoteGeneratedMaterial(request);
            std::cout << "promoted: " << result.authored_material_path.string() << '\n'
                      << "generated_hash: " << result.generated_material_hash.ToHex() << '\n'
                      << "created: " << (result.authored_file_created ? "true" : "false") << '\n';
            return 0;
        }

        kpengine::asset::ModelArchiveDatabase archive{archive_root / "archive.sqlite3"};
        if (command.command == "integrity")
        {
            archive.IntegrityCheck();
            std::cout << "archive: OK\n";
            return 0;
        }

        if (command.command == "status" || command.command == "diagnostics")
        {
            const std::string source_option = Option(command, "source", true);
            if (IsAudioPath(source_option))
            {
                kpengine::asset::ImportProviderRequest request{};
                request.asset_root = asset_root;
                request.archive_root = archive_root;
                request.source_path = PathFromUtf8(source_option);
                const auto status = kpengine::asset::AudioImportService{}.Status(request);
                std::cout << "source: " << kpengine::asset::ArchiveProbeStatusName(status.status)
                          << '\n'
                          << "path: " << status.normalized_source_path << '\n'
                          << "diagnostic: " << status.diagnostic << '\n';
                if (!status.product_path.empty())
                    std::cout << "product: " << status.product_path.string() << '\n'
                              << "hash: " << status.product_hash.ToHex() << '\n';
                if (command.command == "diagnostics")
                {
                    kpengine::asset::ModelArchiveDatabase audio_archive{
                        archive_root / "archive.sqlite3", 2500,
                        kpengine::asset::ModelArchiveOpenMode::ReadOnly};
                    audio_archive.IntegrityCheck();
                    std::cout << "archive: OK\n";
                }
                return status.status == kpengine::asset::ArchiveProbeStatus::UpToDate ? 0 : 2;
            }

            const std::string source =
                kpengine::asset::NormalizeAssetRelativePath(source_option);
            const auto snapshot = archive.FindSource(source);
            if (!snapshot.has_value())
            {
                std::cout << "source: missing\n";
                return 2;
            }
            PrintSnapshot(*snapshot);
            if (command.command == "diagnostics")
            {
                archive.IntegrityCheck();
                std::cout << "archive: OK\n";
            }
            return 0;
        }

        if (command.command == "inspect")
        {
            const std::string logical_model_path = Option(command, "model", true);
            const auto snapshot = archive.FindSourceByLogicalPath(logical_model_path);
            if (!snapshot.has_value())
            {
                std::cout << "model: missing\n";
                return 2;
            }
            PrintSnapshot(*snapshot);
            if (snapshot->source.status != kpengine::asset::SourceImportStatus::Ready)
            {
                throw kpengine::asset::ModelArchiveError(
                    kpengine::asset::ModelArchiveErrorCode::SourceNotFound,
                    "logical model source is not ready: " + logical_model_path);
            }

            const kpengine::asset::ProductRecord *model_record = nullptr;
            for (const auto &source_product : snapshot->source_products)
            {
                if (source_product.asset_type != kpengine::asset::ArchiveProductType::Model)
                {
                    continue;
                }
                for (const auto &product : snapshot->products)
                {
                    if (product.asset_type == kpengine::asset::ArchiveProductType::Model &&
                        product.content_hash == source_product.content_hash)
                    {
                        model_record = &product;
                        break;
                    }
                }
                if (model_record != nullptr)
                {
                    break;
                }
            }
            if (model_record == nullptr)
            {
                throw kpengine::asset::ModelArchiveError(
                    kpengine::asset::ModelArchiveErrorCode::InvalidDatabase,
                    "logical model source has no Model product");
            }

            const std::filesystem::path model_path = archive.ArchiveRoot() /
                                                      model_record->relative_path;
            std::cout << "model_path: " << model_path.string() << '\n';

            const auto read_started = std::chrono::steady_clock::now();
            const std::vector<std::byte> model_bytes = ReadBytes(model_path);
            const auto read_finished = std::chrono::steady_clock::now();
            const auto decode_started = read_finished;
            const kpengine::asset::NativeModelProduct product =
                kpengine::asset::DeserializeNativeModel(model_bytes);
            const auto decode_finished = std::chrono::steady_clock::now();
            std::string product_diagnostic;
            if (model_bytes.size() != model_record->byte_size ||
                product.product_hash != model_record->content_hash ||
                !kpengine::asset::VerifyArchiveProduct(
                    model_path, kpengine::asset::ArchiveProductType::Model, model_bytes,
                    product_diagnostic, archive.ArchiveRoot(), product.product_hash))
            {
                throw kpengine::asset::ModelArchiveError(
                    kpengine::asset::ModelArchiveErrorCode::CorruptProduct,
                    product_diagnostic.empty()
                        ? "archive Model product failed integrity verification: " +
                              model_path.string()
                        : product_diagnostic);
            }
            const auto read_seconds = std::chrono::duration<double>(read_finished - read_started);
            const auto decode_seconds = std::chrono::duration<double>(decode_finished - decode_started);
            std::cout << std::fixed << std::setprecision(6)
                      << "format_version: " << product.format_version << '\n'
                      << "format_features: " << product.format_features << '\n'
                      << "product_bytes: " << product.product_bytes << '\n'
                      << "decoded_payload_bytes: " << product.decoded_payload_bytes << '\n'
                      << "vertex_count: " << product.data.vertices.size() << '\n'
                      << "index_count: " << product.data.indices.size() << '\n'
                      << "section_count: " << product.data.sections.size() << '\n'
                      << "material_count: " << product.data.material_references.size() << '\n'
                      << "vertex_stride: " << product.vertex_stride << '\n'
                      << "index_stride: " << product.index_stride << '\n'
                      << "read_seconds: " << read_seconds.count() << '\n'
                      << "decode_seconds: " << decode_seconds.count() << '\n';
            return 0;
        }

        PrintUsage();
        throw std::invalid_argument("unknown command: " + command.command);
    }
}

#if defined(_WIN32)
int wmain(int argc, wchar_t **argv)
{
    std::vector<std::string> utf8_storage;
    std::vector<char *> utf8_arguments;
    utf8_storage.reserve(static_cast<std::size_t>(argc));
    utf8_arguments.reserve(static_cast<std::size_t>(argc));
    for (int index = 0; index < argc; ++index)
    {
        const int required = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argv[index], -1,
                                                  nullptr, 0, nullptr, nullptr);
        if (required <= 0)
        {
            std::cerr << "command-line argument is not valid Unicode\n";
            return 2;
        }
        std::string converted(static_cast<std::size_t>(required), '\0');
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argv[index], -1,
                                converted.data(), required, nullptr, nullptr) <= 0)
        {
            std::cerr << "failed to convert command-line argument to UTF-8\n";
            return 2;
        }
        converted.pop_back();
        utf8_storage.push_back(std::move(converted));
    }
    for (std::string &argument : utf8_storage) utf8_arguments.push_back(argument.data());
    try
    {
        return Run(ParseArguments(argc, utf8_arguments.data()));
    }
    catch (const std::exception &error)
    {
        std::cerr << "error: " << error.what() << '\n';
        return 2;
    }
}
#else
int main(int argc, char **argv)
{
    try
    {
        return Run(ParseArguments(argc, argv));
    }
    catch (const kpengine::asset::ModelImportError &error)
    {
        std::cerr << "import error (" << static_cast<int>(error.Code()) << "): "
                  << error.what() << '\n';
    }
    catch (const kpengine::asset::MaterialPromotionError &error)
    {
        std::cerr << "promotion error (" << static_cast<int>(error.Code()) << "): "
                  << error.what() << '\n';
    }
    catch (const kpengine::asset::ModelArchiveError &error)
    {
        std::cerr << "archive error (" << static_cast<int>(error.Code()) << "): "
                  << error.what() << '\n';
    }
    catch (const std::exception &error)
    {
        std::cerr << "error: " << error.what() << '\n';
    }
    return 1;
}
#endif
