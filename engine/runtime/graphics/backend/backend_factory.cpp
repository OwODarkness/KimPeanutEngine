#include "common/render_backend.h"
#if KPENGINE_GRAPHICS_ENABLE_OPENGL
#include "opengl/opengl_backend.h"
#endif
#if KPENGINE_GRAPHICS_ENABLE_VULKAN
#include "vulkan/vulkan_backend.h"
#endif
#if KPENGINE_GRAPHICS_ENABLE_WEBGL2
#include "webgl2/webgl2_backend.h"
#endif

namespace kpengine::graphics
{
    std::unique_ptr<RenderBackend> RenderBackend::CreateGraphicsBackEnd(GraphicsAPIType api)
    {
        switch (api)
        {
#if KPENGINE_GRAPHICS_ENABLE_OPENGL
        case GraphicsAPIType::GRAPHICS_API_OPENGL:
            return std::make_unique<OpenglBackend>();
#endif
#if KPENGINE_GRAPHICS_ENABLE_VULKAN
        case GraphicsAPIType::GRAPHICS_API_VULKAN:
            return std::make_unique<VulkanBackend>();
#endif
#if KPENGINE_GRAPHICS_ENABLE_WEBGL2
        case GraphicsAPIType::GRAPHICS_API_WEBGL2:
            return std::make_unique<WebGL2Backend>();
#endif
        default:
            return nullptr;
        }
    }
}
