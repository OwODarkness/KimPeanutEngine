#pragma once

#include <memory>
#include <string>

#include "runtime/host/application_host.h"

namespace kpengine::animation
{
    std::unique_ptr<runtime::IApplicationHost> CreateAnimationViewer(std::string path, bool vsync);
}
