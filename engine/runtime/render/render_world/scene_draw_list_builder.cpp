#include "render/render_world/scene_draw_list.h"

#include <algorithm>
#include <limits>
#include <unordered_map>
#include <utility>

#include "data/mesh.h"

#include "render/render_resource_resolver.h"

namespace kpengine::render
{
    namespace
    {
        bool SupportsPass(const MaterialTemplateDesc &desc, MaterialPass pass)
        {
            return std::find(desc.compatible_passes.begin(), desc.compatible_passes.end(), pass) !=
                   desc.compatible_passes.end();
        }

        MeshProxy MakeDrawPacketProxy(const MeshProxy &source)
        {
            // SceneDrawItem is a draw packet. Copy only the scalar snapshot
            // state needed by sorting and recording; section_materials belongs
            // to the RenderWorld snapshot and must not be copied per section.
            MeshProxy packet{};
            packet.handle = source.handle;
            packet.mesh = source.mesh;
            packet.material = source.material;
            packet.world_transform = source.world_transform;
            packet.world_bounds = source.world_bounds;
            packet.flags = source.flags;
            packet.lod_bias = source.lod_bias;
            return packet;
        }
    }

    SceneDrawLists SceneDrawListBuilder::Build(
        const std::vector<MeshProxy> &visible_proxies, const MaterialSystem &materials,
        const RenderResourceResolver &resource_resolver, MaterialPass pass)
    {
        SceneDrawLists draw_lists;
        draw_lists.opaque.reserve(visible_proxies.size());
        draw_lists.alpha_blend.reserve(visible_proxies.size());

        const auto append_item = [&](const MeshProxy &proxy, uint32_t section_index)
        {
            if (!proxy.material.IsValid() ||
                materials.GetInstanceResolution(proxy.material).state != MaterialResourceState::Ready)
            {
                return;
            }

            const MaterialTemplateHandle template_handle =
                materials.GetInstanceTemplate(proxy.material);
            const MaterialTemplateDesc *const template_desc = materials.FindTemplate(template_handle);
            const graphics::PipelineHandle pipeline =
                resource_resolver.FindMaterialPipeline(template_handle, pass);
            const std::optional<MaterialDrawClass> draw_class =
                materials.GetDrawClass(proxy.material);
            if (!template_desc || !SupportsPass(*template_desc, pass) ||
                !pipeline.IsValid() || !draw_class)
            {
                return;
            }

            SceneDrawItem item{MakeDrawPacketProxy(proxy), pipeline, section_index};
            if (pass == MaterialPass::GBuffer)
                item.instanced_pipeline = resource_resolver.FindMaterialPipeline(
                    template_handle, MaterialPass::GBufferInstanced);
            if (*draw_class == MaterialDrawClass::Opaque)
            {
                draw_lists.opaque.push_back(std::move(item));
            }
            else
            {
                draw_lists.alpha_blend.push_back(std::move(item));
            }
        };

        for (const MeshProxy &proxy : visible_proxies)
        {
            if (!proxy.mesh.IsValid())
            {
                continue;
            }

            const std::vector<data::MeshSection> *const sections =
                resource_resolver.FindMeshSections(proxy.mesh);
            if (sections == nullptr || sections->empty())
            {
                append_item(proxy, std::numeric_limits<uint32_t>::max());
                continue;
            }

            for (std::size_t section_index = 0; section_index < sections->size(); ++section_index)
            {
                const data::MeshSection &section = (*sections)[section_index];
                if (section.index_count == 0 ||
                    section_index > std::numeric_limits<uint32_t>::max())
                {
                    continue;
                }
                MeshProxy section_proxy = MakeDrawPacketProxy(proxy);
                section_proxy.material = proxy.GetMaterialForSection(section.material_index);
                append_item(section_proxy, static_cast<uint32_t>(section_index));
            }
        }
        SortOpaque(draw_lists.opaque);
        return draw_lists;
    }

    SceneDrawLists SceneDrawListBuilder::Build(
        const std::vector<VisibleMeshSection> &visible_sections,
        const MaterialSystem &materials, const RenderResourceResolver &resource_resolver,
        MaterialPass pass, bool sort_opaque)
    {
        SceneDrawLists draw_lists;
        draw_lists.opaque.reserve(visible_sections.size());
        draw_lists.alpha_blend.reserve(visible_sections.size());

        // A mesh's sections usually share one material, so resolve each material
        // once per call instead of once per section.
        struct ResolvedMaterial
        {
            graphics::PipelineHandle pipeline;
            graphics::PipelineHandle instanced_pipeline;
            MaterialDrawClass draw_class = MaterialDrawClass::Opaque;
            bool drawable = false;
        };
        std::unordered_map<MaterialInstanceHandle, ResolvedMaterial> resolved_materials;
        const auto resolve_material = [&](MaterialInstanceHandle material) -> const ResolvedMaterial & {
            const auto [entry, inserted] = resolved_materials.try_emplace(material);
            if (!inserted)
            {
                return entry->second;
            }
            ResolvedMaterial &resolved = entry->second;
            if (materials.GetInstanceResolution(material).state != MaterialResourceState::Ready)
            {
                return resolved;
            }
            const MaterialTemplateHandle template_handle = materials.GetInstanceTemplate(material);
            const MaterialTemplateDesc *const template_desc = materials.FindTemplate(template_handle);
            resolved.pipeline = resource_resolver.FindMaterialPipeline(template_handle, pass);
            if (pass == MaterialPass::GBuffer)
                resolved.instanced_pipeline = resource_resolver.FindMaterialPipeline(
                    template_handle, MaterialPass::GBufferInstanced);
            const std::optional<MaterialDrawClass> draw_class = materials.GetDrawClass(material);
            resolved.drawable = template_desc != nullptr && SupportsPass(*template_desc, pass) &&
                                resolved.pipeline.IsValid() && draw_class.has_value();
            if (resolved.drawable)
            {
                resolved.draw_class = *draw_class;
            }
            return resolved;
        };

        for (const VisibleMeshSection &visible_section : visible_sections)
        {
            const MeshProxy &proxy = visible_section.proxy;
            if (!proxy.mesh.IsValid() || !proxy.material.IsValid())
            {
                continue;
            }
            const ResolvedMaterial &resolved = resolve_material(proxy.material);
            if (!resolved.drawable)
            {
                continue;
            }
            SceneDrawItem item{MakeDrawPacketProxy(proxy), resolved.pipeline,
                               visible_section.section_index};
            item.instanced_pipeline = resolved.instanced_pipeline;
            if (resolved.draw_class == MaterialDrawClass::Opaque)
            {
                draw_lists.opaque.push_back(std::move(item));
            }
            else
            {
                draw_lists.alpha_blend.push_back(std::move(item));
            }
        }
        if (sort_opaque) SortOpaque(draw_lists.opaque);
        return draw_lists;
    }
}
