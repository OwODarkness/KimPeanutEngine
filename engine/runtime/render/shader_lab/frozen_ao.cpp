#include "frozen_ao.h"

#include "asset/asset_product.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/prepared_render_asset_catalog.h"

#include <algorithm>
#include <cstring>

namespace kpengine::render
{
    bool FrozenAo::Prepare(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets,
                           uint32_t width, uint32_t height, std::array<std::vector<uint8_t>, 4> &planes)
    {
        const size_t count = size_t(width) * height;
        if (!count || planes[0].size() != count || planes[1].size() != 4 * count ||
            planes[2].size() != 8 * count || planes[3].size() != count) return false;
        reference_ = std::move(planes[3]);
        depth_.resize(count);
        std::memcpy(depth_.data(), planes[1].data(), count * sizeof(float));
        // RHI has no single-channel float upload. The filter samples only .r.
        planes[1].resize(count * 8);
        for (size_t i = 0; i < count; ++i)
        {
            const float pair[]{depth_[i], 0.f};
            std::memcpy(planes[1].data() + 8 * i, pair, sizeof(pair));
        }
        // The negative Vulkan viewport reverses the fullscreen UVs relative to output rows.
        // Keep native upload order, align only the CPU mask to the filter's result.
        if (backend.GetGraphicsAPI() == GraphicsAPIType::GRAPHICS_API_VULKAN)
            for (size_t y = 0; y < height / 2; ++y)
                std::swap_ranges(depth_.begin() + y * width, depth_.begin() + (y + 1) * width,
                                 depth_.begin() + (height - 1 - y) * width);
        constexpr std::array formats{TextureFormat::TEXTURE_FORMAT_R8_UNORM, TextureFormat::TEXTURE_FORMAT_RG32F,
                                     TextureFormat::TEXTURE_FORMAT_RGBA16F};
        for (size_t i = 0; i < textures_.size(); ++i)
        {
            data::TextureData texture;
            texture.width = width;
            texture.height = height;
            texture.format = formats[i];
            texture.pixels = std::move(planes[i]);
            graphics::TextureSettings settings;
            settings.format = texture.format;
            settings.usage = graphics::TextureUsage::TEXTURE_USAGE_SAMPLE | graphics::TextureUsage::TEXTURE_USAGE_TRANSFER_DST;
            textures_[i] = backend.CreateTexture(texture, settings);
            if (!textures_[i].IsValid()) return false;
        }
        if (!fullscreen_.Initialize(backend)) return false;
        for (size_t i = 0; i < filters_.size(); ++i)
        {
            if (!filters_[i].PrepareFilter(backend, assets, i == 1)) return false;
            const auto program = assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(
                i ? BuiltInRenderAsset::ShaderLabAoRadiusOne : BuiltInRenderAsset::ScreenSpaceAoFilterProgram));
            if (!program) return false;
            const auto shader = assets.Get<asset::ShaderResource>(program->GetData(
                ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL));
            if (!shader || !shader->data) return false;
            const auto &data = *shader->data;
            hashes_[i] = data.byte_code.empty() ? asset::Sha256(data.source).ToHex() :
                asset::Sha256(std::as_bytes(std::span(data.byte_code))).ToHex();
        }
        return hashes_[0] != hashes_[1];
    }

    bool FrozenAo::Record(FrameContext &frame, graphics::CommandRecorder &recorder, bool radius_one)
    {
        return filters_[radius_one].RecordFilter(frame, textures_[0], textures_[1], textures_[2], fullscreen_, recorder);
    }

    void FrozenAo::Cleanup(graphics::RenderBackend &backend)
    {
        for (auto &filter : filters_) filter.Cleanup(backend);
        fullscreen_.Cleanup(backend);
        for (auto &texture : textures_)
        {
            if (texture.IsValid()) backend.DestroyTexture(texture);
            texture = {};
        }
        std::vector<float>().swap(depth_);
        std::vector<uint8_t>().swap(reference_);
    }
}
