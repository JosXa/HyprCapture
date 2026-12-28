#pragma once

#include "shared/protocol.hpp"

#include <optional>
#include <span>
#include <string>

namespace hyprcapture {

constexpr int RECORDING_INDICATOR_WIDTH = 96;
constexpr int RECORDING_INDICATOR_HEIGHT = 28;
constexpr int RECORDING_INDICATOR_GAP = 6;

struct IndicatorMonitor {
    std::string name;
    Rect        bounds;
    Rect        unreserved;
};

struct IndicatorPlacement {
    std::string monitor;
    int         x = 0;
    int         y = 0;

    bool operator==(const IndicatorPlacement&) const = default;
};

std::optional<IndicatorPlacement> placeRecordingIndicator(const Rect& recorded, std::span<const IndicatorMonitor> monitors);

}
