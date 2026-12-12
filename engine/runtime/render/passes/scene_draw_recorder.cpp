#include "scene_draw_recorder.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <utility>
#include <vector>

#include "asset/mesh.h"
#include "render/render_resource_resolver.h"
#include "render/render_shader_data.h"

namespace kpengine::render
{
    namespace
    {
        struct alignas(16) SelectionGpuData
        {
            Vector4f selected{};
        };

        // Shadow and G-buffer draws share a mapped slot until submission.
        PerObjectData BuildObjectData(const MeshProxy &proxy, const SubmittedTransformHistory &history)
        {
            PerObjectData object{};
            object.model = Matrix4f::MakeTransformMatrix(proxy.world_transform).Transpose();
            const auto previous = history.FindPrevious(proxy.handle);
            object.previous_submitted_model = previous
                ? Matrix4f::MakeTransformMatrix(*previous).Transpose() : object.model;
            object.temporal_state = {previous ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f};
            // Zero is reserved for pixels without a renderable.
            object.temporal_identity = PackTemporalIdentity(proxy.handle.id + 1u);
            return object;
        }

        uint64_t GetObjectUniformKey(RenderableHandle handle)
        {
            return (uint64_t{0x4b01} << 48u) |
                   (static_cast<uint64_t>(handle.id) << 16u) | handle.generation;
        }

        uint64_t GetSelectionUniformKey(RenderableHandle handle)
        {
            return (uint64_t{0x4b02} << 48u) |
                   (static_cast<uint64_t>(handle.id) << 16u) | handle.generation;
        }

    }

    std::size_t SceneDrawRecorder::FrameObjectStateKeyHash::operator()(
        const FrameObjectStateKey &key) const noexcept
    {
        std::size_t seed = std::hash<uint32_t>{}(key.renderable.id);
        seed ^= std::hash<uint16_t>{}(key.renderable.generation) + 0x9e3779b9u +
                (seed << 6u) + (seed >> 2u);
        seed ^= std::hash<uint8_t>{}(static_cast<uint8_t>(key.pass)) + 0x9e3779b9u +
                (seed << 6u) + (seed >> 2u);
        return seed;
    }

    void SceneDrawRecorder::BeginFrame(std::vector<MeshProxy> snapshot,
                                       uint64_t world_revision)
    {
        if (world_revision != section_packets_world_revision_)
        {
            section_packets_world_revision_ = world_revision;
            section_packets_ready_ = false;
        }
        snapshot_ = std::move(snapshot);
        transform_history_.BeginFrame(snapshot_);
        frame_object_states_.clear();
        frame_material_bindings_.clear();
        profile_counters_ = {};
    }

    void SceneDrawRecorder::CommitSubmittedFrame(bool accepted)
    {
        transform_history_.CommitFrame(accepted);
    }

    std::size_t SceneDrawRecorder::FrameMaterialBindingKeyHash::operator()(
        const FrameMaterialBindingKey &key) const noexcept
    {
        std::size_t seed = 0;
        const auto combine = [&seed](std::size_t value) {
            seed ^= value + 0x9e3779b9u + (seed << 6u) + (seed >> 2u);
        };
        combine(std::hash<uint32_t>{}(key.renderable.id));
        combine(std::hash<uint32_t>{}(key.renderable.generation));
        combine(std::hash<uint32_t>{}(key.material.id));
        combine(std::hash<uint32_t>{}(key.material.generation));
        combine(std::hash<uint8_t>{}(static_cast<uint8_t>(key.pass)));
        combine(std::hash<uint32_t>{}(key.per_pass_buffer.id));
        combine(std::hash<uint32_t>{}(key.per_pass_buffer.generation));
        combine(std::hash<std::size_t>{}(key.per_pass_offset));
        combine(std::hash<std::size_t>{}(key.per_pass_range));
        return seed;
    }

    void SceneDrawRecorder::Clear()
    {
        snapshot_.clear();
        section_packets_.clear();
        section_packets_world_revision_ = 0;
        section_packets_ready_ = false;
        frame_object_states_.clear();
        frame_material_bindings_.clear();
        transform_history_.Reset();
        profile_counters_ = {};
    }

    const std::vector<VisibleMeshSection> &SceneDrawRecorder::BuildSectionCandidates(
        const RenderResourceResolver &resource_resolver)
    {
        if (!section_packets_ready_)
        {
            const auto started = std::chrono::steady_clock::now();
            section_packets_ =
                SceneVisibility::BuildSectionCandidates(snapshot_, resource_resolver);
            profile_counters_.section_packet_build_cpu_ms +=
                std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - started)
                    .count();
            ++profile_counters_.section_packet_build_calls;
            profile_counters_.section_packets_built += section_packets_.size();
            section_packets_ready_ = true;
        }
        return section_packets_;
    }

    std::vector<VisibleMeshSection> SceneDrawRecorder::BuildVisibleSections(
        const Matrix4f &view_projection,
        const RenderResourceResolver &resource_resolver)
    {
        const auto started = std::chrono::steady_clock::now();
        const std::vector<VisibleMeshSection> &section_packets =
            BuildSectionCandidates(resource_resolver);
        std::vector<VisibleMeshSection> visible_sections =
            SceneVisibility::FilterVisibleSections(view_projection, section_packets);
        profile_counters_.section_packet_build_cpu_ms +=
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started)
                .count();
        ++profile_counters_.section_packet_build_calls;
        profile_counters_.section_packets_built += visible_sections.size();
        return visible_sections;
    }

    uint64_t SceneDrawRecorder::DrawMeshSections(
        const RenderResourceResolver &resource_resolver,
        graphics::CommandRecorder &recorder, graphics::MeshHandle mesh,
        uint32_t section_index, uint32_t instance_count) const
    {
        uint64_t draw_count = 0;
        const std::vector<data::MeshSection> *const sections =
            resource_resolver.FindMeshSections(mesh);
        if (sections == nullptr || sections->empty() ||
            section_index == std::numeric_limits<uint32_t>::max())
        {
            if (section_index == std::numeric_limits<uint32_t>::max())
            {
                if (sections == nullptr || sections->empty())
                {
                    recorder.DrawIndexed(0, instance_count);
                    return 1;
                }
                for (const data::MeshSection &section : *sections)
                {
                    if (section.index_count != 0)
                    {
                        recorder.DrawIndexed(section.index_count, instance_count,
                                             section.index_start);
                        ++draw_count;
                    }
                }
            }
            return draw_count;
        }

        if (section_index < sections->size())
        {
            const data::MeshSection &section = (*sections)[section_index];
            if (section.index_count != 0)
            {
                recorder.DrawIndexed(section.index_count, instance_count, section.index_start);
                ++draw_count;
            }
        }
        return draw_count;
    }

    SceneDrawRecordResult SceneDrawRecorder::RecordShadowCaster(
        const MeshProxy &proxy, const UniformAllocation &per_pass,
        graphics::PipelineHandle pipeline, FrameContext &frame_context,
        const RenderResourceResolver &resource_resolver,
        graphics::CommandRecorder &recorder, uint32_t section_index)
    {
        if (!proxy.flags.visible || !proxy.flags.casts_shadow || !proxy.mesh.IsValid() ||
            !pipeline.IsValid())
        {
            return {};
        }

        const UniformAllocation per_object =
            frame_context.UpdateStableUniform(GetObjectUniformKey(proxy.handle),
                                              BuildObjectData(proxy, transform_history_));
        if (!per_pass.IsValid() || !per_object.IsValid())
        {
            return {};
        }

        const std::vector<graphics::ResourceBinding> draw_bindings{
            graphics::UniformBufferBinding{0, 0, per_pass.buffer, per_pass.offset,
                                           per_pass.range},
            graphics::UniformBufferBinding{0, 1, per_object.buffer, per_object.offset,
                                           per_object.range}};
        const FrameResourceBinding resource_binding = frame_context.CreateOrGetStableBindingSet(
            0x534841444f575f42ull, pipeline, draw_bindings);
        if (!resource_binding.IsValid())
        {
            return {};
        }

        if (!recorder.BindPipeline(pipeline)) return {};
        recorder.BindMesh(proxy.mesh);
        if (!recorder.BindResourceBindings(pipeline, resource_binding.descriptor_set,
                                      resource_binding.dynamic_offsets)) return {};
        const uint64_t draw_count = DrawMeshSections(resource_resolver,recorder,proxy.mesh,section_index);
        return {true, draw_count, draw_count};
    }

    SceneDrawRecordResult SceneDrawRecorder::RecordMeshProxy(
        const MeshProxy &proxy, const UniformAllocation &per_pass,
        FrameContext &frame_context, MaterialSystem &materials,
        const RenderResourceResolver &resource_resolver,
        graphics::CommandRecorder &recorder, MaterialPass pass,
        uint32_t section_index)
    {
        if (!proxy.flags.visible || !proxy.mesh.IsValid())
        {
            return {};
        }

        if(pass==MaterialPass::GBuffer)
        {
            if(const auto *packet=resource_resolver.GpuClusters().Find(proxy.handle,section_index))
            {
                const auto pipeline=resource_resolver.FindClusterGpuPipeline(materials.GetInstanceTemplate(proxy.material));
                const auto binding=frame_context.CreateMaterialBinding(materials,resource_resolver,proxy.material,
                    {graphics::UniformBufferBinding{0,0,per_pass.buffer,per_pass.offset,per_pass.range},
                     graphics::StorageBufferBinding{0,10,packet->instances,0,packet->instance_bytes,graphics::StorageBindingAccess::ReadOnly},
                     graphics::StorageBufferBinding{0,11,packet->records,0,packet->record_bytes,graphics::StorageBindingAccess::ReadOnly}},pass,pipeline);
                if(!binding.IsValid()||!recorder.BindPipeline(pipeline)||!recorder.BindGeometry(packet->geometry)||
                    !recorder.BindResourceBindings(pipeline,binding.descriptor_set,binding.dynamic_offsets))return {};
                const auto limit=resource_resolver.MaxIndirectDrawCount();
                if(!limit)return {};
                uint64_t calls=0;
                for(uint32_t first=0;first<packet->command_count;)
                {
                    const auto count=std::min(limit,packet->command_count-first);
                    if(!recorder.DrawIndexedIndirect(packet->commands,uint64_t(packet->first_command+first)*20,count))return {};
                    first+=count;++calls;
                }
                return {true,calls,1};
            }
        }
        const FrameObjectStateKey object_key{proxy.handle, pass};
        auto object_it = frame_object_states_.find(object_key);
        if (object_it == frame_object_states_.end())
        {
            FrameObjectState state{};
            state.per_object = frame_context.UpdateStableUniform(
                GetObjectUniformKey(proxy.handle), BuildObjectData(proxy, transform_history_));
            if (pass == MaterialPass::GBuffer)
            {
                const SelectionGpuData selection_value{
                    {proxy.flags.selected ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f}};
                state.selection = frame_context.UpdateStableUniform(
                    GetSelectionUniformKey(proxy.handle), selection_value);
            }
            object_it = frame_object_states_.emplace(object_key, state).first;
        }
        const FrameObjectState &object_state = object_it->second;
        if (!per_pass.IsValid() || !object_state.per_object.IsValid())
        {
            return {};
        }

        const FrameMaterialBindingKey binding_key{
            proxy.handle, proxy.material, pass, per_pass.buffer,
            per_pass.offset, per_pass.range};
        auto binding_it = frame_material_bindings_.find(binding_key);
        if (binding_it == frame_material_bindings_.end())
        {
            std::vector<graphics::ResourceBinding> draw_bindings{
                graphics::UniformBufferBinding{0, 0, per_pass.buffer, per_pass.offset,
                                               per_pass.range},
                graphics::UniformBufferBinding{0, 1, object_state.per_object.buffer,
                                               object_state.per_object.offset,
                                               object_state.per_object.range}};
            if (pass == MaterialPass::GBuffer)
            {
                if (!object_state.selection.IsValid())
                {
                    return {};
                }
                draw_bindings.emplace_back(graphics::UniformBufferBinding{
                    0, 9, object_state.selection.buffer, object_state.selection.offset,
                    object_state.selection.range});
            }
            const FrameMaterialBinding resolved = frame_context.CreateMaterialBinding(
                materials, resource_resolver, proxy.material, draw_bindings, pass);
            binding_it = frame_material_bindings_.emplace(binding_key, resolved).first;
        }
        const FrameMaterialBinding &material_binding = binding_it->second;
        if (!frame_context.IsMaterialBindingCurrent(material_binding))
        {
            return {};
        }

        if (!recorder.BindPipeline(material_binding.pipeline)) return {};
        const auto cluster=pass==MaterialPass::GBuffer ? resource_resolver.Clusters().Find(proxy.handle) : nullptr;
        const auto material_template=materials.FindTemplate(materials.GetInstanceTemplate(proxy.material));
        const bool cluster_material=resource_resolver.cluster_settings.mode!=ClusterReferenceSettings::Mode::Gpu && cluster && material_template && material_template->shading_model==MaterialShadingModel::StandardPbr &&
            material_template->pipeline_state.blend_mode==MaterialBlendMode::Opaque;
        if(cluster_material) {if(!recorder.BindGeometry(cluster->geometry)) return {};}
        else recorder.BindMesh(proxy.mesh);
        if (!recorder.BindResourceBindings(material_binding.pipeline,
                                      material_binding.descriptor_set,
                                      material_binding.dynamic_offsets)) return {};
        uint64_t draw_count=0;
        if(cluster_material)
        {
            for(auto id:cluster->clusters)
            {
                const auto &c=cluster->product->clusters[id];
                if(section_index!=std::numeric_limits<uint32_t>::max() && c.section!=section_index) continue;
                // Zero identifies conventional fallback in the cluster diagnostic.
                recorder.DrawIndexed(c.index_count,1,c.first_index,0,id+1);++draw_count;
            }
        }
        else draw_count=DrawMeshSections(resource_resolver,recorder,proxy.mesh,section_index);
        profile_counters_.scalar_draws += draw_count;
        return {true, draw_count, draw_count};
    }

    SceneDrawRecordResult SceneDrawRecorder::RecordTransparentSection(
        const SceneDrawItem &item, const UniformAllocation &per_pass,
        graphics::PipelineHandle pipeline, graphics::SampledTextureBinding depth,
        FrameContext &frame, const MaterialSystem &materials,
        const RenderResourceResolver &resolver, graphics::CommandRecorder &recorder)
    {
        const auto &proxy = item.proxy;
        if (!pipeline.IsValid() || !per_pass.IsValid() || !proxy.mesh.IsValid() || !proxy.flags.visible)
            return {};
        const auto object = frame.UpdateStableUniform(GetObjectUniformKey(proxy.handle),
                                                      BuildObjectData(proxy, transform_history_));
        if (!object.IsValid()) return {};

        // Use the same bound PBR material layout with the single-target forward pipeline.
        const auto binding = frame.CreateMaterialBinding(materials, resolver, proxy.material,
            {graphics::UniformBufferBinding{0, 0, per_pass.buffer, per_pass.offset, per_pass.range},
             graphics::UniformBufferBinding{0, 1, object.buffer, object.offset, object.range},
             depth}, MaterialPass::GBuffer, pipeline);
        if (!frame.IsMaterialBindingCurrent(binding) || !recorder.BindPipeline(pipeline)) return {};
        recorder.BindMesh(proxy.mesh);
        if (!recorder.BindResourceBindings(pipeline, binding.descriptor_set, binding.dynamic_offsets)) return {};
        const auto count = DrawMeshSections(resolver, recorder, proxy.mesh, item.section_index);
        profile_counters_.scalar_draws += count;
        return {!recorder.HasRecordingFailure(), count, count};
    }

    std::vector<size_t> SceneDrawRecorder::BuildScalarUniformReserves(
        std::span<const SceneDrawItem> items, const MaterialSystem &materials,
        const FrameContext &frame_context) const
    {
        const size_t capacity = frame_context.GetUniformCapacity();
        const size_t alignment = frame_context.GetUniformAlignment();
        const auto aligned = [alignment, capacity](size_t value) {
            return std::min(capacity, (value + alignment - 1) / alignment * alignment);
        };
        const size_t object = aligned(sizeof(PerObjectData));
        const size_t per_object = object + aligned(sizeof(SelectionGpuData));
        std::vector<size_t> reserves(items.size() + 1);
        // Scalar shadows may still need one object record per snapshot handle.
        reserves.back() = snapshot_.size() > capacity / std::max(size_t{1}, object)
            ? capacity : snapshot_.size() * object;
        for (size_t i = items.size(); i-- > 0;)
        {
            const auto *type = materials.FindTemplate(materials.GetInstanceTemplate(items[i].proxy.material));
            const size_t parameters = type ? type->parameters.size() : 0;
            // A parameter uses at most one vec4 value and one bindless index.
            const size_t constants = parameters > capacity / 32 ? capacity : aligned(parameters * 32);
            reserves[i] = std::min(capacity, reserves[i + 1] + per_object + constants);
        }
        return reserves;
    }

    std::optional<SceneDrawRecordResult> SceneDrawRecorder::TryRecordMeshBatch(
        std::span<const SceneDrawItem> items, uint64_t batch_index,
        const UniformAllocation &per_pass, FrameContext &frame_context,
        MaterialSystem &materials, const RenderResourceResolver &resource_resolver,
        graphics::CommandRecorder &recorder, size_t scalar_reserve)
    {
        if (resource_resolver.Clusters().Active()) return std::nullopt;
        if (items.size() < 2 || items.size() > kSceneInstanceBatchCapacity || !per_pass.IsValid() ||
            batch_index >= (uint64_t{1} << 48u))
            return std::nullopt;
        if (frame_context.GetUniformAlignment() > 256)
        { ++profile_counters_.instance_abi_unavailable; return std::nullopt; }
        struct InstanceGpuBatch
        {
            std::array<PerObjectData, kSceneInstanceBatchCapacity> objects;
            std::array<SelectionGpuData, kSceneInstanceBatchCapacity> selections;
        } data{};
        static_assert(offsetof(InstanceGpuBatch, selections) % 256 == 0);
        for (size_t i = 0; i < items.size(); ++i)
        {
            if (!SceneDrawListBuilder::CanInstanceTogether(items.front(), items[i])) return std::nullopt;
            const auto &proxy = items[i].proxy;
            data.objects[i] = BuildObjectData(proxy, transform_history_);
            data.selections[i].selected = {proxy.flags.selected ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f};
        }
        static_assert(sizeof(data.objects) <= 16384 && sizeof(data.selections) <= 16384);
        const auto written_before = frame_context.GetProfileCounters().uniform_write_bytes;
        const auto uniform = frame_context.UpdateStableUniform(
            (uint64_t{0x4b03} << 48u) | batch_index, &data, sizeof(data), scalar_reserve);
        if (!uniform.IsValid())
        { ++profile_counters_.instance_allocation_fallbacks; return std::nullopt; }
        const auto written_bytes = frame_context.GetProfileCounters().uniform_write_bytes - written_before;
        const std::vector<graphics::ResourceBinding> bindings{
            graphics::UniformBufferBinding{0, 0, per_pass.buffer, per_pass.offset, per_pass.range},
            graphics::UniformBufferBinding{0, 1, uniform.buffer, uniform.offset, sizeof(data.objects)},
            graphics::UniformBufferBinding{0, 9, uniform.buffer,
                uniform.offset + offsetof(InstanceGpuBatch, selections), sizeof(data.selections)}};
        const auto binding = frame_context.CreateMaterialBinding(materials, resource_resolver,
            items.front().proxy.material, bindings, MaterialPass::GBufferInstanced);
        // Only pre-recording failures may fall back; a rejected command fails the graph.
        if (!frame_context.IsMaterialBindingCurrent(binding))
        { ++profile_counters_.instance_allocation_fallbacks; return std::nullopt; }
        if (!recorder.BindPipeline(binding.pipeline)) return SceneDrawRecordResult{};
        recorder.BindMesh(items.front().proxy.mesh);
        if (!recorder.BindResourceBindings(binding.pipeline, binding.descriptor_set, binding.dynamic_offsets))
            return SceneDrawRecordResult{};
        const auto draws = DrawMeshSections(resource_resolver, recorder, items.front().proxy.mesh,
            items.front().section_index, static_cast<uint32_t>(items.size()));
        ++profile_counters_.instance_batches;
        profile_counters_.instanced_objects += items.size();
        profile_counters_.instance_upload_bytes += written_bytes;
        return SceneDrawRecordResult{true, draws, draws * items.size()};
    }

    void SceneDrawRecorder::ObserveBatchPlan(std::span<const SceneDrawBatch> batches)
    {
        for (const auto &batch : batches)
        {
            ++profile_counters_.batch_breaks[static_cast<size_t>(batch.reason)];
            if (batch.count == 1 && batch.reason == SceneBatchBreak::MissingAbi)
                ++profile_counters_.instance_abi_unavailable;
        }
    }
}
