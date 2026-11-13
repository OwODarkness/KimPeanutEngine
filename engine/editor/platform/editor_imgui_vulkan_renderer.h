#ifndef KPENGINE_EDITOR_IMGUI_VULKAN_RENDERER_H
#define KPENGINE_EDITOR_IMGUI_VULKAN_RENDERER_H

#include <cstdint>
#include <string>
#include <unordered_map>

#include <vulkan/vulkan.h>

#include "editor/platform/editor_imgui_rhi_renderer.h"
#include "editor/platform/editor_imgui_renderer.h"

namespace kpengine::graphics{
    class VulkanEditorBridge;
}

namespace kpengine::editor
{
    class EditorImguiVulkanRenderer : public IEditorImguiRenderer
    {
    public:
        ~EditorImguiVulkanRenderer() = default;

        bool Initialize(graphics::IEditorPresentationBridge *presentation_bridge) override;
        void Shutdown() override;

        void NewFrame() override;
        void Render() override;
        void SetBackgroundColor(const ui::UiColor &color) override;
        void SetBloomShaders(const data::ShaderData *vertex,
                             const data::ShaderData *fragment) override;
        ImTextureID GetTextureID(const graphics::RenderTargetView &view) override;
        void DrawSceneImage(ImTextureID texture_id, const ImVec2 &size) override;
        void DrawSceneImagePrimitive(ImDrawList *draw_list, ImTextureID texture_id,
                                     const ImVec2 &minimum,
                                     const ImVec2 &maximum) override;
    private:
        void CreateDescriptorPool();
        void CreateSceneSampler();
        void ReleaseSceneTextures();

        graphics::VulkanEditorBridge *editor_bridge_ = nullptr;
        EditorImguiRhiRenderer rhi_renderer_;
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
        VkSampler scene_sampler_ = VK_NULL_HANDLE;
        // Keep one descriptor per borrowed render-target view. The main
        // viewport and Debug Viewer are recorded into the same ImGui command
        // buffer and may reference different views in one frame.
        std::unordered_map<uintptr_t, VkDescriptorSet> scene_textures_;
        bool imgui_backend_initialized_ = false;
        ui::UiColor background_color_{0.1f, 0.1f, 0.1f, 1.f};
        std::string last_glow_diagnostic_;
        std::string last_rhi_diagnostic_;
    };

}

#endif
