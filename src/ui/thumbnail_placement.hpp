#pragma once

#include <QMargins>
#include <QPoint>
#include <QSize>

namespace hyprcapture::ui {

constexpr int THUMBNAIL_POINTER_GAP = 20;
constexpr int THUMBNAIL_SCREEN_MARGIN = 16;

struct ThumbnailPlacement {
    bool     anchorRight = false;
    bool     anchorBottom = false;
    QMargins margins;

    bool operator==(const ThumbnailPlacement&) const = default;
};

ThumbnailPlacement placeThumbnail(const QPoint& pointer, const QSize& screen, const QSize& thumbnail);

} // namespace hyprcapture::ui
