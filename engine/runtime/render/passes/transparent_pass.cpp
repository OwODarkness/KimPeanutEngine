#include "transparent_pass.h"

#include <cstddef>
#include <string_view>

#include "asset/shader.h"
#include "asset/shader_program.h"
#include "data/mesh.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/prepared_render_asset_catalog.h"
#include "render/render_camera.h"
#include "render/render_target.h"
#include "render/temporal_jitter.h"

namespace kpengine::render
{
    bool TransparentPass::PrepareResources(graphics::RenderBackend &backend,
                                           const PreparedRenderAssetCatalog &assets,
                                           const data::PipelineArtifact &pipeline)
    {
        if (cull_back_.IsValid()) return true;
        std::string_view program_name;
        for (const auto &dependency : pipeline.dependencies)
        {
            if (dependency.name != "transparent" && dependency.name != "glass_transmission") continue;
            if (!program_name.empty()) return false;
            program_name = dependency.name;
        }
        if (program_name.empty()) return false;
        const auto program = assets.GetPipelineProgram(pipeline, program_name);
        if (!program) return false;
        const auto vertex = assets.Get<asset::ShaderResource>(program->GetData(
            ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL));
        const auto fragment = assets.Get<asset::ShaderResource>(program->GetData(
            ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL));
        if (!vertex || !fragment || !vertex->data || !fragment->data ||
            vertex->status != asset::ShaderStatus::Ready || fragment->status != asset::ShaderStatus::Ready)
            return false;

        graphics::PipelineDesc desc{};
        desc.vert_shader = vertex->data.get();
        desc.frag_shader = fragment->data.get();
        desc.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RGBA16F};
        desc.depth_attachment_format = TextureFormat::TEXTURE_FORMAT_UNKNOW;
        desc.binding_descs = {{0, sizeof(data::Vertex), false}};
        desc.attri_descs = {
            {0, 0, graphics::VertexFormat::VERTEX_FORMAT_THREE_FLOATS, offsetof(data::Vertex, position)},
            {1, 0, graphics::VertexFormat::VERTEX_FORMAT_TWO_FLOATS, offsetof(data::Vertex, tex_coord)},
        };
        constexpr auto uniform = graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC;
        constexpr auto sampler = graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER;
        // FrameContext binds the full PBR sampler set even though this pass only reads albedo.
        desc.descriptor_binding_descs = {{
            {0, 1, uniform, ShaderStage::SHADER_STAGE_VERTEX},
            {1, 1, uniform, ShaderStage::SHADER_STAGE_VERTEX},
            {2, 1, sampler, ShaderStage::SHADER_STAGE_FRAGMENT},
            {3, 1, uniform, ShaderStage::SHADER_STAGE_FRAGMENT},
            {4, 1, sampler, ShaderStage::SHADER_STAGE_FRAGMENT},
            {5, 1, sampler, ShaderStage::SHADER_STAGE_FRAGMENT},
            {6, 1, sampler, ShaderStage::SHADER_STAGE_FRAGMENT},
            {7, 1, sampler, ShaderStage::SHADER_STAGE_FRAGMENT},
            {8, 1, sampler, ShaderStage::SHADER_STAGE_FRAGMENT},
        }};
        auto &blend = desc.blend_attachment_state;
        blend.blend_enabled = true;
        blend.src_color_blend_factor = graphics::BlendFactor::BLEND_FACTOR_SRC_ALPHA;
        // Glass filters the HDR background per channel and adds a small surface contribution.
        blend.dst_color_blend_factor = program_name == "glass_transmission"
            ? graphics::BlendFactor::BLEND_FACTOR_SRC_COLOR
            : graphics::BlendFactor::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.src_alpha_blend_factor = graphics::BlendFactor::BLEND_FACTOR_ZERO;
        blend.dst_alpha_blend_factor = graphics::BlendFactor::BLEND_FACTOR_ONE;

        // The vertex stage mirrors Y on Vulkan to match the fullscreen lighting output.
        desc.raster_state.front_face = backend.GetGraphicsAPI() == GraphicsAPIType::GRAPHICS_API_VULKAN
            ? graphics::FrontFace::FRONT_FACE_CLOCKWISE : graphics::FrontFace::FRONT_FACE_COUNTER_CLOCKWISE;
        desc.raster_state.cull_mode = graphics::CullMode::CULL_MODE_BACK;
        cull_back_ = backend.CreatePipelineResource(desc);
        desc.raster_state.cull_mode = graphics::CullMode::CULL_MODE_FRONT;
        cull_front_ = backend.CreatePipelineResource(desc);
        desc.raster_state.cull_mode = graphics::CullMode::CULL_MODE_NONE;
        double_sided_ = backend.CreatePipelineResource(desc);
        if (cull_back_.IsValid() && cull_front_.IsValid() && double_sided_.IsValid()) return true;
        Cleanup(backend);
        return false;
    }

    void TransparentPass::Cleanup(graphics::RenderBackend &backend)
    {
        if (double_sided_.IsValid()) backend.DestroyPipelineResource(double_sided_);
        if (cull_front_.IsValid()) backend.DestroyPipelineResource(cull_front_);
        if (cull_back_.IsValid()) backend.DestroyPipelineResource(cull_back_);
        double_sided_ = {};
        cull_front_ = {};
        cull_back_ = {};
    }

    SceneDrawRecordResult TransparentPass::Record(
        FrameContext &frame, const RenderCamera &camera, Vector2f jitter,
        const RenderTarget &gbuffer, const FullscreenPassResources &fullscreen,
        SceneDrawRecorder &draws, MaterialSystem &materials,
        const RenderResourceResolver &resolver, graphics::CommandRecorder &recorder) const
    {
        const auto depth = gbuffer.GetSampledDepthTexture();
        if (!cull_back_.IsValid() || !depth.IsValid() || !fullscreen.LinearSampler().IsValid()) return {};
        const auto visible = draws.BuildVisibleSections(camera.GetViewProjectionMatrix(), resolver);
        auto items = SceneDrawListBuilder::Build(visible, materials, resolver, MaterialPass::GBuffer, false).alpha_blend;
        if (items.empty()) return {true, 0, 0};
        SceneDrawListBuilder::SortAlphaBackToFront(items, camera.GetPosition(), camera.GetForward());

        auto camera_data = camera.GetCameraData();
        camera_data.proj = ApplyTemporalJitter(camera_data.proj.Transpose(), jitter).Transpose();
        const auto per_pass = frame.AllocateUniform(camera_data);
        if (!per_pass.IsValid()) return {};
        const graphics::SampledTextureBinding depth_binding{0, 4, depth, fullscreen.LinearSampler()};
        SceneDrawRecordResult result{};
        for (const auto &item : items)
        {
            const auto *material = materials.FindTemplate(materials.GetInstanceTemplate(item.proxy.material));
            if (!material) return result;
            const auto &state = material->pipeline_state;
            const auto pipeline = state.double_sided ? double_sided_ :
                state.cull_mode == MaterialCullMode::Front ? cull_front_ : cull_back_;
            const auto draw = draws.RecordTransparentSection(item, per_pass, pipeline, depth_binding,
                                                             frame, materials, resolver, recorder);
            result.draw_calls += draw.draw_calls;
            result.sections += draw.sections;
            if (!draw.succeeded) return result;
        }
        result.succeeded = true;
        return result;
    }
}
