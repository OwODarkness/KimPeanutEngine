#include "render_backend.h"
#include <algorithm>
#include <unordered_set>
namespace kpengine::graphics{
    bool RenderBackend::ConfigureGpuProfilePasses(std::span<const uint32_t> pass_ids)
    {
        if (gpu_profile_pass_configuration_finalized_ ||
            pass_ids.size() > kMaxGpuProfilePasses)
        {
            return false;
        }
        std::unordered_set<uint32_t> unique_ids;
        unique_ids.reserve(pass_ids.size());
        for (const uint32_t pass_id : pass_ids)
        {
            if (!unique_ids.insert(pass_id).second)
            {
                return false;
            }
        }
        gpu_profile_pass_ids_.assign(pass_ids.begin(), pass_ids.end());
        return true;
    }

    void RenderBackend::BindWindowResize(EventDispatcher<ResizeEvent>& dispatcher)
    {
        dispatcher.Bind(std::bind(&RenderBackend::FramebufferResizeCallback, this, std::placeholders::_1));
    }

    void RenderBackend::FramebufferResizeCallback(const ResizeEvent& event) 
    {
        width_ = event.width;
        height_ = event.height;
    }
    
}
