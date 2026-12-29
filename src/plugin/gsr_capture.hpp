#pragma once

#include "shared/protocol.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hyprcapture {

struct GsrMonitor {
    Rect   bounds;
    double scale = 1.0;
};

std::vector<std::string> gsrCaptureArguments(const Rect& geometry, std::span<const GsrMonitor> monitors, std::string_view codec);

}
