#pragma once

#include <cstddef>
#include <string_view>
#include "render_profile.h"

namespace kpengine::render
{
    // Frozen flat-stat compatibility; never used to discover or register graph instances.
    const char *LegacyRenderProfilePassName(RenderProfilePass pass) noexcept;
    size_t LegacyRenderProfilePassIndex(std::string_view instance_id) noexcept;
}
