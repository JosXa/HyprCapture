#include "shared/recording_indicator.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace hyprcapture {
namespace {

bool contains(const Rect& outer, const Rect& inner) {
    return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.width <= outer.x + outer.width && inner.y + inner.height <= outer.y + outer.height;
}

bool overlaps(const Rect& a, const Rect& b) {
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

IndicatorPlacement placementOn(const IndicatorMonitor& monitor, const Rect& indicator) {
    return {.monitor = monitor.name,
            .x = static_cast<int>(std::lround(indicator.x - monitor.bounds.x)),
            .y = static_cast<int>(std::lround(indicator.y - monitor.bounds.y))};
}

std::optional<IndicatorPlacement> placeBesideRecording(const Rect& recorded, std::span<const IndicatorMonitor> monitors, Rect IndicatorMonitor::* area) {
    constexpr double width = RECORDING_INDICATOR_WIDTH;
    constexpr double height = RECORDING_INDICATOR_HEIGHT;
    constexpr double gap = RECORDING_INDICATOR_GAP;
    const double     left = std::floor(recorded.x);
    const double     top = std::floor(recorded.y);
    const double     right = std::ceil(recorded.x + recorded.width);
    const double     bottom = std::ceil(recorded.y + recorded.height);

    for (const auto& indicator : {Rect{right - width, top - gap - height, width, height},
                                  Rect{right - width, bottom + gap, width, height},
                                  Rect{right + gap, top, width, height},
                                  Rect{left - gap - width, top, width, height}}) {
        for (const auto& monitor : monitors) {
            if (contains(monitor.*area, indicator))
                return placementOn(monitor, indicator);
        }
    }
    return std::nullopt;
}

}

std::optional<IndicatorPlacement> placeRecordingIndicator(const Rect& recorded, std::span<const IndicatorMonitor> monitors) {
    if (recorded.width <= 0.0 || recorded.height <= 0.0)
        return std::nullopt;

    for (const auto area : {&IndicatorMonitor::unreserved, &IndicatorMonitor::bounds}) {
        if (const auto placement = placeBesideRecording(recorded, monitors, area))
            return placement;
    }

    for (const auto& monitor : monitors) {
        const Rect corner{monitor.unreserved.x + monitor.unreserved.width - RECORDING_INDICATOR_GAP - RECORDING_INDICATOR_WIDTH,
                          monitor.unreserved.y + RECORDING_INDICATOR_GAP,
                          RECORDING_INDICATOR_WIDTH,
                          RECORDING_INDICATOR_HEIGHT};
        if (contains(monitor.bounds, corner) && !overlaps(corner, recorded))
            return placementOn(monitor, corner);
    }
    return std::nullopt;
}

}
