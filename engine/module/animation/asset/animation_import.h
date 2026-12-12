#pragma once

#include <filesystem>

#include "module/animation/runtime/animation.h"

namespace kpengine::animation
{
    // Decode into an independent CPU product. An invalid source throws before publication.
    Model ImportModel(const std::filesystem::path &path);
}
