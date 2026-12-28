#include "shared/recording_indicator.hpp"

#include <cstdlib>
#include <iostream>
#include <vector>

using namespace hyprcapture;

const IndicatorMonitor ultrawide{"HDMI-A-1", {0, 0, 3840, 1620}, {0, 38, 3840, 1582}};
const IndicatorMonitor secondary{"DP-2", {3840, 0, 1920, 1080}, {3840, 0, 1920, 1080}};

void expectPlacement(const char* scenario, const Rect& recorded, const std::vector<IndicatorMonitor>& monitors, const std::optional<IndicatorPlacement>& expected) {
    const auto actual = placeRecordingIndicator(recorded, monitors);
    if (actual == expected)
        return;
    std::cerr << scenario << ": ";
    if (actual)
        std::cerr << actual->monitor << ' ' << actual->x << ',' << actual->y << '\n';
    else
        std::cerr << "no placement\n";
    std::exit(1);
}

int main() {
    expectPlacement("above", {1000, 400, 1352, 790}, {ultrawide}, IndicatorPlacement{"HDMI-A-1", 2278, 372});
    expectPlacement("below when the top is taken", {1000, 40, 1352, 790}, {ultrawide}, IndicatorPlacement{"HDMI-A-1", 2278, 836});
    expectPlacement("right of a full-height region", {0, 38, 1822, 1582}, {ultrawide}, IndicatorPlacement{"HDMI-A-1", 1828, 38});
    expectPlacement("left of a full-height region at the right edge", {2000, 0, 1840, 1620}, {ultrawide}, IndicatorPlacement{"HDMI-A-1", 1920, 0});
    expectPlacement("over the status bar as a last resort", {0, 38, 3840, 1582}, {ultrawide}, IndicatorPlacement{"HDMI-A-1", 3766, 10});
    expectPlacement("outside fractional edges", {1000.4, 400.6, 1351.2, 789.8}, {ultrawide}, IndicatorPlacement{"HDMI-A-1", 2278, 372});
    expectPlacement("on the other monitor", {0, 0, 3840, 1620}, {ultrawide, secondary}, IndicatorPlacement{"DP-2", 6, 0});
    expectPlacement("nowhere when every monitor is recorded", {0, 0, 5760, 1620}, {ultrawide, secondary}, std::nullopt);
    expectPlacement("nowhere on a fully recorded monitor", {0, 0, 3840, 1620}, {ultrawide}, std::nullopt);
    expectPlacement("nowhere without a recorded area", {}, {ultrawide}, std::nullopt);
}
