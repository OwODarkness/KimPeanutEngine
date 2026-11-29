#pragma once

#include <string_view>

namespace kpengine::runtime::command
{
    constexpr bool IsCanonicalCommandName(std::string_view name) noexcept
    {
        bool segment_start = true;
        bool after_underscore = false;
        bool qualified = false;
        for (const char value : name)
        {
            if (value == '.')
            {
                if (segment_start || after_underscore) return false;
                qualified = true;
                segment_start = true;
                continue;
            }
            if (segment_start)
            {
                if (value < 'a' || value > 'z') return false;
                segment_start = false;
            }
            else if (value == '_')
            {
                if (after_underscore) return false;
                after_underscore = true;
                continue;
            }
            else if (!((value >= 'a' && value <= 'z') || (value >= '0' && value <= '9')))
                return false;
            after_underscore = false;
        }
        if (segment_start || after_underscore) return false;
        return qualified || name == "help" || name == "stats" ||
               name == "shutdown" || name == "version";
    }
}
