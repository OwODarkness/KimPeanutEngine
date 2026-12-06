#ifndef KPENGINE_GRAPHICS_VULKAN_RESOURCE_USAGE_H
#define KPENGINE_GRAPHICS_VULKAN_RESOURCE_USAGE_H

#include <vulkan/vulkan.h>
#include "common/command_recorder.h"

namespace kpengine::graphics
{
    inline VkPipelineStageFlags2 VulkanResourceStage(ResourcePipelineStage stage) noexcept
    {
        switch (stage)
        {
        case ResourcePipelineStage::FragmentShader: return VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        case ResourcePipelineStage::ComputeShader: return VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        case ResourcePipelineStage::RayTracingShader: return VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR;
        case ResourcePipelineStage::Transfer: return VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        case ResourcePipelineStage::VertexShader: return VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
        case ResourcePipelineStage::DrawIndirect: return VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
        case ResourcePipelineStage::VertexInput: return VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
        case ResourcePipelineStage::Automatic: return VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        }
        return VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    }
}

#endif
