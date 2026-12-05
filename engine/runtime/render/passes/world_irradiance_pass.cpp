#include "world_irradiance_pass.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/prepared_render_asset_catalog.h"
#include "render/frame_context.h"
#include "render/gi/screen_trace_constants.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/ray_tracing/path_tracing_scene_data.h"

namespace kpengine::render
{
    bool WorldIrradiancePass::Requested(const data::PipelineDocument &document)
    {
        for(const auto &pass:document.passes)if(pass.type=="render.world_trace")
        {
            const auto mode=pass.parameters.find("requested_mode");
            if(mode==pass.parameters.end()||std::get<int64_t>(mode->second)==3)return true;
        }
        return false;
    }
    graphics::RenderTargetDesc WorldIrradiancePass::DescribeTarget(WorldGiTarget kind, uint32_t width, uint32_t height)
    {
        graphics::RenderTargetDesc d;
        uint32_t tile = 8;
        auto format = TextureFormat::TEXTURE_FORMAT_RGBA16F;
        if (kind == WorldGiTarget::DistanceRead || kind == WorldGiTarget::DistanceWrite)
        { tile = 16; format = TextureFormat::TEXTURE_FORMAT_RG32F; }
        d.width = WorldIrradianceCache::Columns*tile; d.height = WorldIrradianceCache::Rows*tile;
        if (kind == WorldGiTarget::Rays) { d.width = 128; d.height = 512; }
        if (kind == WorldGiTarget::Query) { d.width = (width+1)/2; d.height = (height+1)/2; }
        d.color_attachments.push_back({format, graphics::RenderTargetLoadOp::Clear,
            graphics::RenderTargetStoreOp::Store, {0,0,0,0}});
        return d;
    }
    RenderTarget *WorldIrradiancePass::Target(WorldGiTarget kind) const noexcept
    {
        switch (kind)
        {
        case WorldGiTarget::Rays: return rays_.get();
        case WorldGiTarget::IrradianceRead: return irradiance_[state_.ReadIndex()].get();
        case WorldGiTarget::IrradianceWrite: return irradiance_[state_.WriteIndex()].get();
        case WorldGiTarget::DistanceRead: return distance_[state_.ReadIndex()].get();
        case WorldGiTarget::DistanceWrite: return distance_[state_.WriteIndex()].get();
        default: return query_.get();
        }
    }
    bool WorldIrradiancePass::PrepareResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets)
    {
        if (!backend.GetCapabilities().SupportsRayTracingPipeline() || !backend.GetCapabilities().SupportsBindlessTextures() ||
            !backend.GetCapabilities().rg32f_render_targets) return false;
        auto *owner = backend.GetRayTracingResourceOwner();
        if (!owner) return false;
        if (!trace_pipeline_.IsValid())
        {
            const auto p = assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(BuiltInRenderAsset::WorldGiTraceProgram));
            if (!p) return false;
            std::array<std::shared_ptr<const asset::ShaderResource>,4> shaders;
            const std::array stages{ShaderStage::SHADER_STAGE_RAYGEN,ShaderStage::SHADER_STAGE_MISS,
                ShaderStage::SHADER_STAGE_VISIBILITY_MISS,ShaderStage::SHADER_STAGE_CLOSEST_HIT};
            for (size_t i=0;i<4;++i)
            {
                shaders[i]=assets.Get<asset::ShaderResource>(p->GetData(stages[i],ShaderFormat::SHADER_FORMAT_GLSL));
                if (!shaders[i] || !shaders[i]->data || shaders[i]->status!=asset::ShaderStatus::Ready) return false;
            }
            graphics::RayTracingPipelineDesc d;
            d.ray_generation_shader=shaders[0]->data.get(); d.miss_shader=shaders[1]->data.get();
            d.visibility_miss_shader=shaders[2]->data.get(); d.closest_hit_shader=shaders[3]->data.get();
            d.max_recursion_depth=1;
            using Type=graphics::DescriptorType;
            d.descriptor_binding_descs={{
                {0,1,Type::DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE,stages[0]},
                {1,1,Type::DESCRIPTOR_TYPE_STORAGE_IMAGE,stages[0]},
                {2,1,Type::DESCRIPTOR_TYPE_UNIFORM,stages[0]},
                {3,1,Type::DESCRIPTOR_TYPE_UNIFORM,stages[3]},
                {4,1,Type::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,stages[1]},
                {5,1,Type::DESCRIPTOR_TYPE_UNIFORM,stages[0]},
                {6,1,Type::DESCRIPTOR_TYPE_STORAGE_BUFFER,stages[0]}}};
            d.descriptor_binding_descs.emplace_back();
            trace_pipeline_=owner->CreateRayTracingPipeline(d);
            if (!trace_pipeline_.IsValid()) return false;
        }
        if (!sampler_.IsValid())
        {
            graphics::SamplerSettings s; s.enable_anisotropy=false;
            s.min_filter=s.mag_filter=graphics::SamplerFilterType::SAMPLER_FILTER_LINEAR;
            sampler_=backend.CreateSampler(s);
        }
        const std::array programs{BuiltInRenderAsset::WorldGiIrradianceProgram,
            BuiltInRenderAsset::WorldGiDistanceProgram,BuiltInRenderAsset::WorldGiQueryProgram};
        for (size_t i=0;i<3;++i)
        {
            if (pipelines_[i].IsValid()) continue;
            const auto p=assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(programs[i]));
            if (!p) return false;
            const auto v=assets.Get<asset::ShaderResource>(p->GetData(ShaderStage::SHADER_STAGE_VERTEX,ShaderFormat::SHADER_FORMAT_GLSL));
            const auto f=assets.Get<asset::ShaderResource>(p->GetData(ShaderStage::SHADER_STAGE_FRAGMENT,ShaderFormat::SHADER_FORMAT_GLSL));
            if (!v||!f||!v->data||!f->data||v->status!=asset::ShaderStatus::Ready||f->status!=asset::ShaderStatus::Ready) return false;
            auto d=FullscreenPassResources::DescribePipeline(*v->data,*f->data);
            d.color_attachment_formats={i==1?TextureFormat::TEXTURE_FORMAT_RG32F:TextureFormat::TEXTURE_FORMAT_RGBA16F};
            d.descriptor_binding_descs.resize(1);
            for (uint32_t b=0;b<4;++b) d.descriptor_binding_descs[0].push_back({b,1,graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,ShaderStage::SHADER_STAGE_FRAGMENT});
            d.descriptor_binding_descs[0].push_back({4,1,graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM,ShaderStage::SHADER_STAGE_FRAGMENT});
            d.descriptor_binding_descs[0].push_back({5,1,graphics::DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER,ShaderStage::SHADER_STAGE_FRAGMENT});
            pipelines_[i]=backend.CreatePipelineResource(d);
            if (!pipelines_[i].IsValid()) return false;
        }
        return sampler_.IsValid();
    }
    bool WorldIrradiancePass::EnsureTargets(graphics::RenderBackend &backend,uint32_t width,uint32_t height)
    {
        const auto ensure=[&](auto &target,WorldGiTarget kind) {
            const auto d=DescribeTarget(kind,width,height);
            if (target && target->IsValid() && target->GetWidth()==d.width && target->GetHeight()==d.height) return true;
            if (target) target->Cleanup();
            target=std::make_unique<RenderTarget>(); target->Initialize(backend,d); return target->IsValid();
        };
        for (size_t i=0;i<2;++i)
            if (!ensure(irradiance_[i],WorldGiTarget::IrradianceRead)||!ensure(distance_[i],WorldGiTarget::DistanceRead)) return false;
        return ensure(rays_,WorldGiTarget::Rays)&&ensure(query_,WorldGiTarget::Query);
    }
    TextureFootprint WorldIrradiancePass::TextureMemory() const
    {
        TextureFootprint total{0,uint64_t{0}};
        for(const auto &target:irradiance_)if(target)total+=target->GetFootprint();
        for(const auto &target:distance_)if(target)total+=target->GetFootprint();
        if(rays_)total+=rays_->GetFootprint();if(query_)total+=query_->GetFootprint();
        return total;
    }
    bool WorldIrradiancePass::PrepareFrameStorage(FrameContext &frame,const ray_tracing::RayTracingSceneView &scene)
    {
        using namespace ray_tracing::path_trace_scene_data;
        if(scene.path_lights.size()>1024)return false;
        std::vector<PathTracingLightGpuData> lights(std::max(size_t{1},scene.path_lights.size()));
        for(size_t i=0;i<scene.path_lights.size();++i)
        {
            const auto &l=scene.path_lights[i];
            for(uint32_t j=0;j<4;++j)
            { lights[i].position_or_type[j]=l.position_or_type[j];lights[i].direction_and_range[j]=l.direction_and_range[j];
              lights[i].color_intensity[j]=l.color_intensity[j];lights[i].parameters[j]=l.parameters[j]; }
        }
        lights_=frame.UploadReadOnlyStorage(std::as_bytes(std::span(lights)),6);
        metadata_=frame.UploadReadOnlyStorage(std::as_bytes(std::span(state_.Records())),5);
        return lights_.buffer.IsValid()&&metadata_.buffer.IsValid();
    }
    WorldGiConstants WorldIrradiancePass::Constants(const RenderCamera &camera,Vector2f jitter,uint32_t width,uint32_t height) const
    {
        const auto trace=MakeScreenTraceConstants(camera,jitter,width,height);
        const auto &s=state_.Settings();
        return {trace.inverse_projection,camera.GetCameraData().view.Transpose().Inverse().Transpose(),
            {float(width),float(height),float((width+1)/2),float((height+1)/2)},
            {s.origin,s.spacing},{s.distance,s.hysteresis,s.normal_bias,s.view_bias},
            {state_.Start(),state_.Updates(),s.rays,state_.Frame()},
            {s.max_age,state_.Initialized(),camera.GetProjectionMode()==CameraProjectionMode::Orthographic?1u:0u,0}};
    }
    bool WorldIrradiancePass::Record(WorldGiStage stage,graphics::RenderBackend &backend,FrameContext &frame,
        const RenderCamera &camera,Vector2f jitter,const ray_tracing::RayTracingSceneView &scene,
        const EnvironmentFrameBindings &environment,const RenderGraphPassContext &context,const FullscreenPassResources &fullscreen)
    {
        const auto uniform=frame.AllocateUniform(Constants(camera,jitter,frame.GetRenderExtent().width,frame.GetRenderExtent().height));
        if (!uniform.IsValid()) return false;
        auto &recorder=context.GetRecorder();
        if (stage==WorldGiStage::Trace)
        {
            if (!state_.Updates()) return true;
            auto *owner=backend.GetRayTracingResourceOwner();
            if (!owner||!scene.top_level.IsValid()||!scene.reference_table.IsValid()||scene.geometries.empty()||scene.path_lights.size()>1024) return false;
            using namespace ray_tracing::path_trace_scene_data;
            PathTracingCameraGpuData c;
            c.scene_data[0]=uint32_t(scene.geometries.size()); c.scene_data[1]=uint32_t(scene.path_instances.size());
            c.scene_data[2]=uint32_t(scene.path_materials.size()); c.scene_data[3]=uint32_t(scene.path_lights.size());
            c.probe_mode=(1u<<11u)|(1u<<12u); c.random_frame_index=state_.Frame();
            c.light_radiance.w_=environment.ibl_enabled?environment.ibl_intensity:0;
            const auto camera_uniform=frame.AllocateUniform(c);
            const auto &light_buffer=lights_;
            if (!camera_uniform.IsValid()||!light_buffer.buffer.IsValid()) return false;
            const size_t index=frame.GetFrameIndex();
            if (trace_bindings_.size()<=index) trace_bindings_.resize(index+1);
            if (trace_bindings_[index].IsValid()) owner->DestroyRayTracingResourceBindingSet(trace_bindings_[index]);
            using namespace graphics;
            trace_bindings_[index]=owner->CreateRayTracingResourceBindingSet(trace_pipeline_,{0,{
                RayTracingAccelerationStructureBinding{0,0,scene.top_level},
                RayTracingStorageTextureBinding{0,1,rays_->GetColorAttachmentTexture(0),StorageBindingAccess::WriteOnly},
                UniformBufferBinding{0,2,camera_uniform.buffer,camera_uniform.offset,camera_uniform.range},
                RayTracingBufferReferenceTableBinding{0,3,scene.reference_table},
                SampledTextureBinding{0,4,environment.panorama.texture,environment.panorama.sampler},
                UniformBufferBinding{0,5,uniform.buffer,uniform.offset,uniform.range},
                RayTracingStorageBufferBinding{0,6,light_buffer.buffer,light_buffer.offset,light_buffer.range,StorageBindingAccess::ReadOnly}},true});
            const auto set=trace_bindings_[index];
            return set.IsValid()&&recorder.BindRayTracingPipeline(trace_pipeline_)&&recorder.BindRayTracingResourceBindings(set)&&
                recorder.DispatchRays({trace_pipeline_,set,state_.Settings().rays,state_.Updates(),1});
        }
        const bool query=stage==WorldGiStage::Query;
        const auto &metadata=metadata_;
        if (!metadata.buffer.IsValid()||!fullscreen.IsReady()) return false;
        const auto texture=[&](RenderFrameResourceRole role) { return context.ResolveTexture(role,RenderGraphAccess::Read); };
        const std::array<const RenderTarget *,4> textures=query?
            std::array<const RenderTarget *,4>{texture(RenderFrameResourceRole::GBuffer),texture(RenderFrameResourceRole::WorldIrradianceWrite),texture(RenderFrameResourceRole::WorldDistanceWrite),texture(RenderFrameResourceRole::WorldDepth)}:
            std::array<const RenderTarget *,4>{rays_.get(),Target(stage==WorldGiStage::Distance?WorldGiTarget::DistanceRead:WorldGiTarget::IrradianceRead),rays_.get(),rays_.get()};
        const auto pipeline=pipelines_[uint32_t(stage)-1];
        graphics::ResourceBindingSetDesc bindings;
        for (uint32_t i=0;i<4;++i)
        {
            if (!textures[i]) return false;
            bindings.bindings.push_back(graphics::SampledTextureBinding{0,i,textures[i]->GetColorAttachmentTexture(query&&i==0?1:0),sampler_});
        }
        bindings.bindings.push_back(graphics::UniformBufferBinding{0,4,uniform.buffer,uniform.offset,uniform.range});
        bindings.bindings.push_back(metadata);
        const auto set=frame.AllocateResourceBindingSet(pipeline,bindings);
        if (!set.IsValid()||!recorder.BindPipeline(pipeline)) return false;
        recorder.BindMesh(fullscreen.Mesh());
        if (!recorder.BindResourceBindings(pipeline,set)) return false;
        recorder.DrawIndexed();
        if (query) state_.Recorded();
        return true;
    }
    void WorldIrradiancePass::ReleaseBindings(graphics::RenderBackend &backend)
    {
        if(auto *owner=backend.GetRayTracingResourceOwner())
            for(auto set:trace_bindings_)if(set.IsValid())owner->DestroyRayTracingResourceBindingSet(set);
        trace_bindings_.clear();
    }
    void WorldIrradiancePass::Cleanup(graphics::RenderBackend &backend)
    {
        ReleaseBindings(backend);
        if (auto *owner=backend.GetRayTracingResourceOwner())
        {
            if (trace_pipeline_.IsValid()) owner->DestroyRayTracingPipeline(trace_pipeline_);
        }
        trace_bindings_.clear(); trace_pipeline_={};
        for (auto &p:pipelines_) { if (p.IsValid()) backend.DestroyPipelineResource(p); p={}; }
        if (sampler_.IsValid()) backend.DestroySampler(sampler_); sampler_={};
        for (auto &t:irradiance_) { if(t)t->Cleanup();t.reset(); }
        for (auto &t:distance_) { if(t)t->Cleanup();t.reset(); }
        if(rays_)rays_->Cleanup();rays_.reset();if(query_)query_->Cleanup();query_.reset();state_={};
    }
}
