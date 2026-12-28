#include "ui/thumbnail_placement.hpp"

#include <algorithm>

namespace hyprcapture::ui {

namespace {

int offsetBesidePointer(int pointer, int screen, int thumbnail) {
    const int last = std::max(THUMBNAIL_SCREEN_MARGIN, screen - thumbnail - THUMBNAIL_SCREEN_MARGIN);
    const int after = pointer + THUMBNAIL_POINTER_GAP;
    const int before = pointer - THUMBNAIL_POINTER_GAP - thumbnail;
    return std::clamp(after <= last ? after : before, THUMBNAIL_SCREEN_MARGIN, last);
}

} // namespace

ThumbnailPlacement placeThumbnail(const QPoint& pointer, const QSize& screen, const QSize& thumbnail) {
    const int left = offsetBesidePointer(pointer.x(), screen.width(), thumbnail.width());
    const int top = offsetBesidePointer(pointer.y(), screen.height(), thumbnail.height());
    const int right = screen.width() - left - thumbnail.width();
    const int bottom = screen.height() - top - thumbnail.height();

    ThumbnailPlacement placement{.anchorRight = left > right, .anchorBottom = top > bottom};
    placement.margins = QMargins(placement.anchorRight ? 0 : left, placement.anchorBottom ? 0 : top, placement.anchorRight ? right : 0, placement.anchorBottom ? bottom : 0);
    return placement;
}

} // namespace hyprcapture::ui
