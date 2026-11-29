#include "tone_map_pipeline_contract.h"

namespace kpengine::render
{
    NativePipelinePassContract DescribeToneMapPipelineContract()
    {
        NativePipelinePassContract contract;
        contract.type = "render.tone_map";
        contract.owner = "Render/ToneMapPass";
        contract.tags = {"render", "post_process"};
        PipelinePortContract hdr;
        hdr.formats = {TextureFormat::TEXTURE_FORMAT_RGBA16F};
        contract.inputs.emplace("hdr", hdr);
        PipelinePortContract color;
        color.usage = RenderGraphUsage::ColorAttachment;
        color.stage = RenderGraphStage::None;
        color.formats = {TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM, TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB};
        contract.outputs.emplace("color", color);
        contract.retained_external_reads = true;
        return contract;
    }
}
