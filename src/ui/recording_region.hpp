#pragma once

#include <QRect>
#include <QWidget>

#include <optional>

class QPainter;

namespace hyprcapture::ui {

void paintRecordingBackdrop(QPainter& painter, const QRect& viewport, const QRect& region);

bool                 saveRecordingRegion(const std::optional<QRect>& region);
std::optional<QRect> takeRecordingRegion();

class RecordingRegionFrame final : public QWidget {
  public:
    RecordingRegionFrame(QScreen* screen, const QRect& region);

  protected:
    void paintEvent(QPaintEvent* event) override;

  private:
    QRect m_region;
};

} // namespace hyprcapture::ui
