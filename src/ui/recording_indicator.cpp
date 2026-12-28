#include "ui/recording_indicator.hpp"

#include "shared/recording_indicator.hpp"

#include <LayerShellQt/Window>

#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QSocketNotifier>

#include <unistd.h>

RecordingIndicator::RecordingIndicator(const QString& monitor, const QPoint& position, std::function<void()> stopRecording)
    : m_stopRecording(std::move(stopRecording)) {
    setWindowTitle(QStringLiteral("Stop recording"));
    setAccessibleName(QStringLiteral("Stop recording"));
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(hyprcapture::RECORDING_INDICATOR_WIDTH, hyprcapture::RECORDING_INDICATOR_HEIGHT);

    winId();
    if (auto* layerWindow = LayerShellQt::Window::get(windowHandle())) {
        for (auto* screen : QGuiApplication::screens()) {
            if (screen->name() != monitor)
                continue;
            windowHandle()->setScreen(screen);
            layerWindow->setScreen(screen);
        }
        layerWindow->setScope("hyprcapture-indicator");
        layerWindow->setLayer(LayerShellQt::Window::LayerOverlay);
        layerWindow->setAnchors(LayerShellQt::Window::Anchors{LayerShellQt::Window::AnchorTop} | LayerShellQt::Window::AnchorLeft);
        layerWindow->setMargins(QMargins(position.x(), position.y(), 0, 0));
        layerWindow->setExclusiveZone(-1);
        layerWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        layerWindow->setDesiredSize(size());
    }

    auto* recordingEnded = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, this);
    connect(recordingEnded, &QSocketNotifier::activated, qApp, &QCoreApplication::quit);

    m_elapsed.start();
    connect(&m_tick, &QTimer::timeout, this, qOverload<>(&QWidget::update));
    m_tick.start(1000);
}

QString RecordingIndicator::elapsedText() const {
    const qint64 seconds = m_elapsed.elapsed() / 1000;
    const auto   twoDigits = [](qint64 value) { return QStringLiteral("%1").arg(value, 2, 10, QLatin1Char('0')); };
    if (seconds < 3600)
        return QStringLiteral("%1:%2").arg(seconds / 60).arg(twoDigits(seconds % 60));
    return QStringLiteral("%1:%2:%3").arg(seconds / 3600).arg(twoDigits(seconds / 60 % 60), twoDigits(seconds % 60));
}

void RecordingIndicator::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const bool   hovered = underMouse();
    const QRectF pill = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(QPen(QColor(255, 255, 255, hovered ? 110 : 40), 1.0));
    painter.setBrush(QColor(24, 26, 30, hovered ? 255 : 240));
    painter.drawRoundedRect(pill, pill.height() / 2.0, pill.height() / 2.0);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(235, 72, 80));
    painter.drawRoundedRect(QRectF(12.0, height() / 2.0 - 5.0, 10.0, 10.0), 2.0, 2.0);

    QFont font = painter.font();
    font.setPixelSize(14);
    font.setFeature("tnum", 1);
    painter.setFont(font);
    painter.setPen(QColor(235, 238, 242));
    painter.drawText(rect().adjusted(27, 0, -8, 0), Qt::AlignCenter, elapsedText());
}

void RecordingIndicator::enterEvent(QEnterEvent*) {
    update();
}

void RecordingIndicator::leaveEvent(QEvent*) {
    update();
}

void RecordingIndicator::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        m_stopRecording();
}
