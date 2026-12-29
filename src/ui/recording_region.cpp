#include "ui/recording_region.hpp"

#include "ui/clipboard_utils.hpp"

#include <LayerShellQt/Window>

#include <QFile>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QScreen>
#include <QWindow>

namespace hyprcapture::ui {
namespace {

constexpr QColor kBackdrop{0, 0, 0, 30};
constexpr QColor kBorder{255, 255, 255, 215};
constexpr int    kUnpaintedEdge = 1;
constexpr int    kBorderWidth = 2;

QString recordingRegionPath() {
    return privateRuntimePath(QStringLiteral("recording-region"));
}

} // namespace

void paintRecordingBackdrop(QPainter& painter, const QRect& viewport, const QRect& region) {
    QPainterPath outside;
    outside.setFillRule(Qt::OddEvenFill);
    outside.addRect(viewport);
    if (region.isEmpty()) {
        painter.fillPath(outside, kBackdrop);
        return;
    }

    const QRect inner = region.adjusted(-kUnpaintedEdge, -kUnpaintedEdge, kUnpaintedEdge, kUnpaintedEdge);
    const QRect outer = inner.adjusted(-kBorderWidth, -kBorderWidth, kBorderWidth, kBorderWidth);
    painter.save();
    painter.setClipRect(viewport);
    outside.addRect(outer.intersected(viewport));
    painter.fillPath(outside, kBackdrop);

    QPainterPath border;
    border.setFillRule(Qt::OddEvenFill);
    border.addRect(outer);
    border.addRect(inner);
    painter.fillPath(border, kBorder);
    painter.restore();
}

bool saveRecordingRegion(const std::optional<QRect>& region) {
    const QString path = recordingRegionPath();
    if (path.isEmpty())
        return false;
    if (!region)
        return !QFile::exists(path) || QFile::remove(path);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.write(QStringLiteral("%1 %2 %3 %4").arg(region->x()).arg(region->y()).arg(region->width()).arg(region->height()).toLatin1());
    return file.commit();
}

std::optional<QRect> takeRecordingRegion() {
    QFile file(recordingRegionPath());
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QList<QByteArray> values = file.readAll().split(' ');
    file.remove();
    if (values.size() != 4)
        return std::nullopt;
    const QRect region(values[0].toInt(), values[1].toInt(), values[2].toInt(), values[3].toInt());
    return region.isEmpty() ? std::nullopt : std::optional(region);
}

RecordingRegionFrame::RecordingRegionFrame(QScreen* screen, const QRect& region) : m_region(region.translated(-screen->geometry().topLeft())) {
    setWindowTitle(QStringLiteral("Recorded region"));
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    setGeometry(screen->geometry());

    winId();
    windowHandle()->setScreen(screen);
    if (auto* layerWindow = LayerShellQt::Window::get(windowHandle())) {
        layerWindow->setScreen(screen);
        layerWindow->setScope("hyprcapture-indicator");
        layerWindow->setLayer(LayerShellQt::Window::LayerOverlay);
        layerWindow->setAnchors(LayerShellQt::Window::Anchors{LayerShellQt::Window::AnchorTop} | LayerShellQt::Window::AnchorBottom |
                                LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight);
        layerWindow->setExclusiveZone(-1);
        layerWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        layerWindow->setDesiredSize(QSize(0, 0));
    }
}

void RecordingRegionFrame::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    paintRecordingBackdrop(painter, rect(), m_region);
}

} // namespace hyprcapture::ui
