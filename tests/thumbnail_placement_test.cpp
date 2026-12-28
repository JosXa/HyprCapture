#include "ui/thumbnail_placement.hpp"

#include <cstdlib>
#include <iostream>

using namespace hyprcapture::ui;

void expectPlacement(const char* scenario, const QPoint& pointer, const ThumbnailPlacement& expected) {
    const auto actual = placeThumbnail(pointer, QSize(3840, 1620), QSize(360, 270));
    if (actual == expected)
        return;
    std::cerr << scenario << ": right " << actual.anchorRight << " bottom " << actual.anchorBottom << " margins " << actual.margins.left() << ',' << actual.margins.top() << ','
              << actual.margins.right() << ',' << actual.margins.bottom() << '\n';
    std::exit(1);
}

int main() {
    expectPlacement("below and right of the pointer", {1000, 400}, {false, false, {1020, 420, 0, 0}});
    expectPlacement("grows upwards and leftwards past the middle", {2400, 1000}, {true, true, {0, 0, 1060, 330}});
    expectPlacement("above and left when the corner has no room", {3830, 1610}, {true, true, {0, 0, 30, 30}});
    expectPlacement("above the pointer at the bottom edge", {1000, 1600}, {false, true, {1020, 0, 0, 40}});
    expectPlacement("inside the screen at the top left corner", {0, 0}, {false, false, {20, 20, 0, 0}});
    return 0;
}
