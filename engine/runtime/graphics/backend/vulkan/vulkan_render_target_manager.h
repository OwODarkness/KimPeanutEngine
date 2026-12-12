#ifndef KPENGINE_RUNTIME_GRAPHICS_VULKAN_RENDER_TARGET_MANAGER_H
#define KPENGINE_RUNTIME_GRAPHICS_VULKAN_RENDER_TARGET_MANAGER_H

#include <vector>

#include <vulkan/vulkan.h>

#include "base/handle.h"
#include "common/command_recorder.h"
#include "common/render_target.h"
#include "common/render_target_readback.h"

namespace kpengine::graphics
{
    class TextureManager;
    class VulkanFrameContext;

    // Owns Vulkan render-target resources and their persistent image-layout state.
    // Recording code selects a handle; it never owns its images or transitions.
    class VulkanRenderTargetManager final
    {
    public:
        struct ReadbackSource
        {
            VkImage image = VK_NULL_HANDLE;
            VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
            VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
            uint32_t width = 0;
            uint32_t height = 0;
        };

        VulkanRenderTargetManager(VkDevice logical_device, GraphicsContext context,
                                  VulkanFrameContext &frame_context,
                                  TextureManager &texture_manager);

        RenderTargetHandle Create(const RenderTargetDesc &desc);
        bool Destroy(RenderTargetHandle handle);
        TextureHandle GetColor(RenderTargetHandle handle) const;
        TextureHandle GetColorAttachment(RenderTargetHandle handle, uint32_t index) const;
        TextureHandle GetDepthAttachment(RenderTargetHandle handle) const;
        TextureHandle GetSampledDepthAttachment(RenderTargetHandle handle) const;
        RenderTargetView GetView(RenderTargetHandle handle) const;
        bool GetReadbackSource(const RenderTargetReadbackRequest &request, ReadbackSource &out_source) const;
        const RenderTargetDesc *GetDesc(RenderTargetHandle handle) const;
        bool SetTransientLeaseDesc(RenderTargetHandle handle, const RenderTargetDesc &desc);

        bool BeginRendering(VkCommandBuffer command_buffer, RenderTargetHandle handle,
                            std::optional<RenderTargetLoadOp> color_load);
        void EndRendering(VkCommandBuffer command_buffer);
        // Moves the target's attachments to the native state the portable usage
        // requires, emitting a barrier only for attachments whose tracked layout
        // differs. The tracked layout is the authority on the current state, so
        // this is safe to call repeatedly and across frames.
        bool RequireUsage(VkCommandBuffer command_buffer, RenderTargetHandle handle,
                          ResourceUsage usage, RenderTargetAttachmentScope scope,
                          ResourcePipelineStage stage = ResourcePipelineStage::Automatic);

        void CreateSwapchainAttachments(uint32_t width, uint32_t height,
                                        uint32_t color_sample_count);
        void DestroySwapchainAttachments();
        void DestroyAll();

    private:
        struct TargetState
        {
            // One layout per color attachment, kept in sync with the attachment.
            std::vector<VkImageLayout> color_layouts;
            std::vector<ResourcePipelineStage> color_read_stages;
            std::vector<bool> color_write_pending;
            VkImageLayout depth_layout = VK_IMAGE_LAYOUT_UNDEFINED;
            ResourcePipelineStage depth_read_stage = ResourcePipelineStage::Automatic;
            bool depth_write_pending = false;
            // A compatible UNORM view avoids applying a second sRGB decode when
            // the editor samples an sRGB scene target for an UNORM presentation path.
            VkImageView editor_preview_view = VK_NULL_HANDLE;
        };

        VkDevice logical_device_ = VK_NULL_HANDLE;
        GraphicsContext context_{};
        VulkanFrameContext *frame_context_ = nullptr;
        TextureManager *texture_manager_ = nullptr;
        std::vector<RenderTargetResource> targets_;
        std::vector<TargetState> states_;
        HandleSystem<RenderTargetHandle> handles_;
        RenderTargetHandle active_target_;
        TextureHandle swapchain_depth_;
        TextureHandle swapchain_color_;
    };
}

#endif
