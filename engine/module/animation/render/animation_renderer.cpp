#include "animation_renderer.h"

#include <bit>
#include <cstddef>
#include <exception>
#include <span>
#include <utility>
#include <vector>

#include "asset/asset_manager.h"
#include "asset/shader_program.h"
#include "config/path.h"
#include "graphics/backend/common/render_backend.h"
#include "module/animation/runtime/animation.h"
#include "render/frame_context.h"
#include "resource/resource_pipeline.h"

namespace kpengine::animation
{
    namespace
    {
        constexpr auto kColor = TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB;
        constexpr auto kDepth = TextureFormat::TEXTURE_FORMAT_D32;

        // The shader uses row_major blocks to consume engine matrices directly.
        struct alignas(16) DrawData
        {
            Matrix4f view_projection;
            Vector4f base_color;
            std::int32_t weight_bone;
            std::int32_t padding[3]{};
        };
        static_assert(sizeof(DrawData) == 96 && sizeof(Matrix4f) == 64);
        static_assert(sizeof(Influence) == 16 && offsetof(Influence, weights) == 8);
        static_assert(std::endian::native == std::endian::little);

        graphics::PipelineHandle CreatePreviewPipeline(graphics::RenderBackend &backend)
        {
            auto &assets = asset::AssetManager::GetInstance();
            const auto id = assets.LoadSync(GetShaderDirectory() + "animation_preview.shader");
            const auto program = assets.GetResource<asset::ShaderProgramResource>(id);
            if (!program)
                return {};

            resource::ResourcePipeline resources;
            resources.Initialize({backend.GetGraphicsAPI()});
            resources.ProcessShader(program->GatherShaders(asset::ShaderProgramVariant::Bound));
            const auto vertex = program->GetShader(ShaderStage::SHADER_STAGE_VERTEX,
                                                   ShaderFormat::SHADER_FORMAT_GLSL);
            const auto fragment = program->GetShader(ShaderStage::SHADER_STAGE_FRAGMENT,
                                                     ShaderFormat::SHADER_FORMAT_GLSL);
            if (!vertex || !fragment || vertex->status != asset::ShaderStatus::Ready ||
                fragment->status != asset::ShaderStatus::Ready || !vertex->data || !fragment->data)
                return {};

            using graphics::DescriptorType;
            using graphics::VertexFormat;
            graphics::PipelineDesc desc{};
            desc.vert_shader = vertex->data.get();
            desc.frag_shader = fragment->data.get();
            desc.binding_descs = {{0, sizeof(Vertex), false}};
            desc.attri_descs = {
                {0, 0, VertexFormat::VERTEX_FORMAT_THREE_FLOATS, offsetof(Vertex, position)},
                {1, 0, VertexFormat::VERTEX_FORMAT_THREE_FLOATS, offsetof(Vertex, normal)},
                {2, 0, VertexFormat::VERTEX_FORMAT_TWO_FLOATS, offsetof(Vertex, uv)}};
            desc.raster_state.cull_mode = graphics::CullMode::CULL_MODE_NONE;
            desc.color_attachment_formats = {kColor};
            desc.depth_attachment_format = kDepth;
            desc.descriptor_binding_descs = {{
                {0, 1, DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_VERTEX},
                {1, 1, DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER, ShaderStage::SHADER_STAGE_VERTEX},
                {2, 1, DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER, ShaderStage::SHADER_STAGE_VERTEX},
                {3, 1, DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT},
                {4, 1, DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER, ShaderStage::SHADER_STAGE_VERTEX}}};
            return backend.CreatePipelineResource(desc);
        }

        graphics::TextureHandle CreateAlbedo(graphics::RenderBackend &backend,
                                              const image_io::ImageBuffer &image)
        {
            data::TextureData data;
            data.semantic = data::TextureSemantic::Color;
            if (image.pixels.empty())
            {
                data.width = data.height = 1;
                data.pixels = {255, 255, 255, 255};
            }
            else
            {
                if (image.format != image_io::ImagePixelFormat::Rgba8 || !image.IsValid())
                    return {};
                data.width = image.width;
                data.height = image.height;
                data.pixels = image.pixels;
            }
            return backend.CreateTexture(data, {});
        }
    }

    struct AnimationRenderer::ResidentModel
    {
        explicit ResidentModel(graphics::RenderBackend &owner) : backend(owner) {}
        ResidentModel(const ResidentModel &) = delete;
        ResidentModel &operator=(const ResidentModel &) = delete;

        ~ResidentModel()
        {
            for (const auto texture : textures)
                if (texture.IsValid())
                    backend.DestroyTexture(texture);
            for (const auto &vertex : geometry.vertices)
                if (vertex.buffer.IsValid())
                    backend.DestroyBufferResource(vertex.buffer);
            if (geometry.indices.buffer.IsValid())
                backend.DestroyBufferResource(geometry.indices.buffer);
            if (influences.buffer.IsValid())
                backend.DestroyBufferResource(influences.buffer);
            if (nodes.buffer.IsValid())
                backend.DestroyBufferResource(nodes.buffer);
        }

        graphics::RenderBackend &backend;
        graphics::GeometryView geometry;
        graphics::StorageBufferBinding influences;
        graphics::StorageBufferBinding nodes;
        std::size_t bone_count = 0;
        std::vector<Section> sections;
        std::vector<graphics::TextureHandle> textures;
        std::vector<Vector4f> colors;
    };

    AnimationRenderer::AnimationRenderer() = default;

    AnimationRenderer::~AnimationRenderer()
    {
        Cleanup();
    }

    bool AnimationRenderer::Initialize(graphics::RenderBackend &backend, std::string &diagnostic)
    try
    {
        if (backend_)
            return view_.IsValid();
        backend_ = &backend;
        pipeline_ = CreatePreviewPipeline(backend);
        graphics::SamplerSettings sampler;
        sampler.enable_anisotropy = false;
        sampler.max_lod = 0.0f;
        sampler_ = backend.CreateSampler(sampler);
        if (!pipeline_.IsValid() || !sampler_.IsValid())
        {
            diagnostic = "Cannot create the animation preview shader pipeline or sampler.";
            Cleanup();
            return false;
        }
        // The UI caches the image descriptor until shutdown. Keep its view stable
        // and project using the displayed panel aspect, even while resizing.
        graphics::RenderTargetDesc desc{};
        desc.width = 1536;
        desc.height = 1280;
        auto &color = desc.color_attachments.emplace_back();
        color.format = kColor;
        color.clear_color = {0.016f, 0.023f, 0.035f, 1.0f};
        desc.depth = graphics::RenderTargetDepthAttachment{kDepth};
        target_ = backend.CreateRenderTarget(desc);
        if (target_.IsValid())
            view_ = backend.GetRenderTargetView(target_);
        if (!view_.IsValid())
        {
            diagnostic = "Cannot create the animation preview target.";
            Cleanup();
            return false;
        }
        return true;
    }
    catch (const std::exception &error)
    {
        Cleanup();
        diagnostic = error.what();
        return false;
    }

    bool AnimationRenderer::UploadModel(const Model &model, std::string &diagnostic)
    {
        const auto influences = std::as_bytes(std::span(model.influences));
        if (!backend_ || model.vertices.empty() || model.vertices.size() != model.influences.size() ||
            model.indices.empty() || model.bones.empty() || model.sections.empty())
        {
            diagnostic = "The preview needs a skinned, indexed mesh.";
            return false;
        }
        const auto storage_limit = backend_->GetCapabilities().max_readonly_storage_buffer_bytes;
        if (influences.size() > storage_limit || model.bones.size() * sizeof(Matrix4f) > storage_limit)
        {
            diagnostic = "The skin exceeds the device's storage buffer limit.";
            return false;
        }

        // Hold the old model until the entire replacement is drawable.
        try
        {
            auto next = std::make_unique<ResidentModel>(*backend_);
            next->sections = model.sections;
            next->bone_count = model.bones.size();
            const auto upload = [this](graphics::BufferRole role, std::span<const std::byte> bytes) {
                return backend_->CreateBuffer(
                    {role, graphics::BufferUpdateMode::Immutable, bytes.size()}, bytes);
            };
            next->geometry.vertices.resize(1);
            auto &vertices = next->geometry.vertices.front().buffer;
            vertices = upload(graphics::BufferRole::Vertex, std::as_bytes(std::span(model.vertices)));
            auto &indices = next->geometry.indices.buffer;
            indices = upload(graphics::BufferRole::Index, std::as_bytes(std::span(model.indices)));
            next->influences = {0, 2, upload(graphics::BufferRole::Storage, influences),
                                0, influences.size()};
            std::vector<std::uint32_t> nodes;
            nodes.reserve(model.bones.size());
            for (const auto &bone : model.bones)
                nodes.push_back(bone.node);
            const auto node_bytes = std::as_bytes(std::span(nodes));
            next->nodes = {0, 4, upload(graphics::BufferRole::Storage, node_bytes), 0, node_bytes.size()};
            if (!vertices.IsValid() || !indices.IsValid() || !next->influences.buffer.IsValid() ||
                !next->nodes.buffer.IsValid())
            {
                diagnostic = "The preview could not upload the skinned geometry.";
                return false;
            }

            next->textures.resize(model.materials.size());
            next->colors.resize(model.materials.size());
            for (const Section &section : next->sections)
            {
                const auto index = section.material;
                if (index >= model.materials.size() || section.index_count == 0 ||
                    section.first_index > model.indices.size() ||
                    section.index_count > model.indices.size() - section.first_index)
                {
                    diagnostic = "The skinned mesh has an invalid material or index range.";
                    return false;
                }
                if (!next->textures[index].IsValid())
                {
                    const Material &material = model.materials[index];
                    next->colors[index] = material.base_color;
                    next->textures[index] = CreateAlbedo(*backend_, material.texture);
                    if (!next->textures[index].IsValid())
                    {
                        diagnostic = "The preview could not upload a base color texture.";
                        return false;
                    }
                }
            }
            if (model_)
                backend_->WaitIdle();
            model_ = std::move(next);
            return true;
        }
        catch (const std::exception &error)
        {
            diagnostic = error.what();
            return false;
        }
    }

    bool AnimationRenderer::Record(render::FrameContext &frame, graphics::CommandRecorder &recorder,
                                   const Pose &pose, const Matrix4f &view_projection,
                                   std::string &diagnostic, int weight_bone)
    try
    {
        if (!frame.IsActive() || !target_.IsValid() || (model_ && model_->bone_count != pose.skin.size()))
        {
            diagnostic = "The animation preview needs an active frame and a matching pose.";
            return false;
        }
        if (!model_)
        {
            if (recorder.BeginRenderTarget(target_))
            {
                recorder.EndRenderTarget();
                if (recorder.RequireRenderTargetUsage(target_, graphics::ResourceUsage::Sampled,
                                                      graphics::RenderTargetAttachmentScope::Colors(1)))
                    return true;
            }
            diagnostic = "Cannot clear the empty animation preview.";
            return false;
        }
        if (weight_bone >= 0 && static_cast<std::size_t>(weight_bone) >= model_->bone_count)
            weight_bone = -1;
        const auto palette = frame.UploadReadOnlyStorage(std::as_bytes(std::span(pose.skin)), 1);
        if (!palette.buffer.IsValid() ||
            !recorder.RequireBufferUsage(palette.buffer, graphics::ResourceUsage::StorageRead,
                                         graphics::ResourcePipelineStage::VertexShader) ||
            !recorder.RequireBufferUsage(model_->influences.buffer, graphics::ResourceUsage::StorageRead,
                                         graphics::ResourcePipelineStage::VertexShader) ||
            !recorder.RequireBufferUsage(model_->nodes.buffer, graphics::ResourceUsage::StorageRead,
                                         graphics::ResourcePipelineStage::VertexShader))
        {
            diagnostic = "Cannot bind the animation palette and skin weights.";
            return false;
        }

        std::vector<graphics::DescriptorSetHandle> bindings(model_->textures.size());
        for (const Section &section : model_->sections)
        {
            const auto index = section.material;
            if (bindings[index].IsValid())
                continue;
            const auto draw = frame.AllocateUniform(
                DrawData{view_projection, model_->colors[index], weight_bone});
            if (!draw.IsValid())
            {
                diagnostic = "The animation preview exhausted the frame uniform buffer.";
                return false;
            }
            bindings[index] = frame.AllocateResourceBindingSet(pipeline_, {0, {
                graphics::UniformBufferBinding{0, 0, draw.buffer, draw.offset, draw.range},
                palette, model_->influences,
                graphics::SampledTextureBinding{0, 3, model_->textures[index], sampler_}, model_->nodes}});
            if (!bindings[index].IsValid())
            {
                diagnostic = "Cannot allocate animation draw bindings.";
                return false;
            }
        }

        if (!recorder.BeginRenderTarget(target_))
        {
            diagnostic = "Cannot begin the animation preview pass.";
            return false;
        }
        bool success = false;
        {
            struct EndPass
            {
                graphics::CommandRecorder &recorder;
                ~EndPass() { recorder.EndRenderTarget(); }
            } end_pass{recorder};
            recorder.SetViewport({0, 0, static_cast<float>(view_.width), static_cast<float>(view_.height)});
            recorder.SetScissor({0, 0, view_.width, view_.height});
            success = recorder.BindPipeline(pipeline_) && recorder.BindGeometry(model_->geometry);
            for (const Section &section : model_->sections)
            {
                if (!success || !recorder.BindResourceBindings(pipeline_, bindings[section.material]))
                {
                    success = false;
                    break;
                }
                recorder.DrawIndexed(section.index_count, 1, section.first_index);
            }
        }
        if (!success || !recorder.RequireRenderTargetUsage(target_, graphics::ResourceUsage::Sampled,
                                                            graphics::RenderTargetAttachmentScope::Colors(1)))
        {
            diagnostic = "Cannot draw or present the skinned mesh.";
            return false;
        }
        return true;
    }
    catch (const std::exception &error)
    {
        diagnostic = error.what();
        return false;
    }

    void AnimationRenderer::Cleanup() noexcept
    {
        if (!backend_)
            return;
        backend_->WaitIdle();
        model_.reset();
        if (target_.IsValid())
            backend_->DestroyRenderTarget(target_);
        if (sampler_.IsValid())
            backend_->DestroySampler(sampler_);
        if (pipeline_.IsValid())
            backend_->DestroyPipelineResource(pipeline_);
        target_ = {};
        view_ = {};
        sampler_ = {};
        pipeline_ = {};
        backend_ = nullptr;
    }
}
