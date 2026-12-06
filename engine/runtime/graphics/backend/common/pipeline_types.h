#ifndef KPENGINE_RUNTIME_GRAPHICS_PIPELINE_TYPES_H
#define KPENGINE_RUNTIME_GRAPHICS_PIPELINE_TYPES_H

#include <vector>
#include <cstdint>
#include "api.h"
#include "enum.h"
#include "descriptor_types.h"
#include "state_types.h"
#include "buffer_types.h"
#include "base/graphics_type.h"
namespace kpengine::data
{
    struct ShaderData;
}
namespace kpengine::graphics
{
    struct ComputePipelineDesc
    {
        // Prepared fixed-size workgroups, scalar storage descriptors in set zero.
        // Uniforms, images, push constants and shared variables are not admitted yet.
        const data::ShaderData *shader = nullptr;
        std::vector<std::vector<DescriptorBindingDesc>> descriptor_binding_descs;
    };

    // Cross Graphics API Pipeline DESC, used for pipeline create
    struct PipelineDesc
    {
        data::ShaderData *vert_shader;
        data::ShaderData *frag_shader;
        data::ShaderData *geom_shader;
        std::vector<VertexBindingDesc> binding_descs;
        std::vector<VertexAttributionDesc> attri_descs;
        PrimitiveTopologyType primitive_topology_type = PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        RasterState raster_state;
        MultisampleState multisample_state;
        BlendAttachmentState blend_attachment_state;
        std::vector<std::vector<DescriptorBindingDesc>> descriptor_binding_descs; // descs[i] means descs in set i
        std::vector<TextureFormat> color_attachment_formats;
        TextureFormat depth_attachment_format;
    };
}

#endif
