#include "ui/result_thumbnail.hpp"

#include "ui/clipboard_utils.hpp"
#include "ui/thumbnail_placement.hpp"

#include <LayerShellQt/Window>

#include <QAbstractButton>
#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QDrag>
#include <QEasingCurve>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QScreen>
#include <QSocketNotifier>
#include <QStyle>
#include <QStyleHints>
#include <QSvgRenderer>
#include <QUrl>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <csignal>
#include <fcntl.h>
#include <optional>
#include <unistd.h>
#include <utility>
#include <vector>

#pragma push_macro("signals")
#undef signals
#include <gio/gdesktopappinfo.h>
#include <gio/gio.h>
#pragma pop_macro("signals")

namespace {

constexpr int kThumbnailMaxWidth = 340;
constexpr int kThumbnailMaxHeight = 220;
constexpr int kThumbnailMinWidth = 180;
constexpr int kThumbnailMinHeight = 64;
constexpr int kCardPadding = 6;
constexpr int kCardActionHeight = 32;
constexpr int kCardRadius = 14;
constexpr int kImageRadius = kCardRadius - kCardPadding;
constexpr int kCardShadow = 16;
constexpr int kDismissSize = 26;
constexpr int kCopyFeedbackMs = 1500;
constexpr int kTranscodeProgressRingSize = 64;
constexpr double kSwipeCloseThreshold = 120.0;
constexpr double kSwipeDeleteThreshold = 90.0;
constexpr int kMaxOpenWithApps = 16;

const QColor kSurface(20, 25, 36);
const QColor kSurfaceEdge(255, 255, 255, 36);
const QColor kImageBackdrop(12, 15, 23);
const QColor kText(205, 214, 230);
const QColor kDismissHover(66, 76, 100);
const QColor kAccent(130, 170, 255);
const QColor kConfirm(134, 220, 170);

constexpr auto kPencilIcon = R"(<path d="M21.174 6.812a1 1 0 0 0-3.986-3.987L3.842 16.174a2 2 0 0 0-.5.83l-1.321 4.352a.5.5 0 0 0 .623.622l4.353-1.32a2 2 0 0 0 .83-.497z"/><path d="m15 5 4 4"/>)";
constexpr auto kPlayIcon = R"(<path d="M8 4.5v15l12-7.5z" fill="currentColor"/>)";
constexpr auto kCopyIcon = R"(<rect width="14" height="14" x="8" y="8" rx="2"/><path d="M4 16c-1.1 0-2-.9-2-2V4c0-1.1.9-2 2-2h10c1.1 0 2 .9 2 2"/>)";
constexpr auto kCheckIcon = R"(<path d="M20 6 9 17l-5-5"/>)";
constexpr auto kCloseIcon = R"(<path d="M18 6 6 18"/><path d="m6 6 12 12"/>)";

void drawIcon(QPainter& painter, const char* shapes, const QRectF& bounds, const QColor& color) {
    QString svg = QStringLiteral(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">%1</svg>)")
                      .arg(QLatin1String(shapes));
    svg.replace(QLatin1String("currentColor"), color.name());
    QSvgRenderer(svg.toUtf8()).render(&painter, bounds);
}

QIcon buttonIcon(const char* shapes, int size, const QColor& color, qreal devicePixelRatio) {
    QPixmap pixmap(QSizeF(size * devicePixelRatio, size * devicePixelRatio).toSize());
    pixmap.setDevicePixelRatio(devicePixelRatio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    drawIcon(painter, shapes, QRectF(0, 0, size, size), color);
    return QIcon(pixmap);
}

struct OpenWithApp {
    QString id;
    QString name;
    QIcon   icon;
};

QColor interpolateColor(const QColor& from, const QColor& to, double amount) {
    amount = std::clamp(amount, 0.0, 1.0);
    const auto mix = [amount](int a, int b) {
        return static_cast<int>(std::round(a * (1.0 - amount) + b * amount));
    };
    return QColor(mix(from.red(), to.red()), mix(from.green(), to.green()), mix(from.blue(), to.blue()), mix(from.alpha(), to.alpha()));
}

} // namespace

class SwipeBackdrop final : public QWidget {
  public:
    explicit SwipeBackdrop(QWidget* parent = nullptr) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

    void setDeleteProgress(double progress) {
        m_deleteProgress = std::clamp(progress, 0.0, 1.0);
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        if (m_deleteProgress <= 0.0)
            return;

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QColor idle(92, 94, 98, 130);
        const QColor danger(220, 38, 38, 245);
        const QColor color = interpolateColor(idle, danger, m_deleteProgress);
        painter.setPen(QPen(color, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);

        const QPointF center(width() / 2.0, height() / 2.0);
        const double scale = std::min(width(), height()) / 120.0;
        const double w = 34.0 * scale;
        const double h = 42.0 * scale;
        const QRectF body(center.x() - w / 2.0, center.y() - h / 2.0 + 5.0 * scale, w, h);
        painter.drawRoundedRect(body, 4.0 * scale, 4.0 * scale);
        painter.drawLine(QPointF(body.left() - 5.0 * scale, body.top() - 7.0 * scale), QPointF(body.right() + 5.0 * scale, body.top() - 7.0 * scale));
        painter.drawLine(QPointF(center.x() - 9.0 * scale, body.top() - 14.0 * scale), QPointF(center.x() + 9.0 * scale, body.top() - 14.0 * scale));
        painter.drawLine(QPointF(center.x() - 6.0 * scale, body.top() - 14.0 * scale), QPointF(center.x() - 10.0 * scale, body.top() - 7.0 * scale));
        painter.drawLine(QPointF(center.x() + 6.0 * scale, body.top() - 14.0 * scale), QPointF(center.x() + 10.0 * scale, body.top() - 7.0 * scale));
        painter.drawLine(QPointF(center.x() - 9.0 * scale, body.top() + 9.0 * scale), QPointF(center.x() - 9.0 * scale, body.bottom() - 8.0 * scale));
        painter.drawLine(QPointF(center.x(), body.top() + 9.0 * scale), QPointF(center.x(), body.bottom() - 8.0 * scale));
        painter.drawLine(QPointF(center.x() + 9.0 * scale, body.top() + 9.0 * scale), QPointF(center.x() + 9.0 * scale, body.bottom() - 8.0 * scale));
    }

  private:
    double m_deleteProgress = 0.0;
};

class TranscodeProgressOverlay final : public QWidget {
  public:
    explicit TranscodeProgressOverlay(QWidget* parent = nullptr) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        connect(&m_spinTimer, &QTimer::timeout, this, [this] {
            m_rotation = std::fmod(m_rotation + 8.0, 360.0);
            update();
        });
        m_spinTimer.setInterval(33);
    }

    void setProgress(double progress) {
        m_failed = false;
        m_progress = std::clamp(progress, 0.0, 1.0);
        setVisible(true);
        if (!m_spinTimer.isActive())
            m_spinTimer.start();
        update();
    }

    void finish(bool success) {
        m_spinTimer.stop();
        m_progress = success ? 1.0 : m_progress;
        m_failed = !success;
        setVisible(!success);
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        if (!isVisible())
            return;

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.fillRect(rect(), QColor(0, 0, 0, 105));

        const int available = std::max(32, std::min(width(), height()) - 20);
        const int side = std::min(kTranscodeProgressRingSize, available);
        const QRectF ring((width() - side) / 2.0, (height() - side) / 2.0, side, side);
        const double penWidth = std::clamp(side / 13.0, 4.0, 9.0);

        painter.setPen(QPen(QColor(255, 255, 255, 72), penWidth, Qt::SolidLine, Qt::RoundCap));
        painter.drawArc(ring, 0, 360 * 16);

        if (!m_failed) {
            painter.setPen(QPen(QColor(59, 130, 246, 235), penWidth, Qt::SolidLine, Qt::RoundCap));
            painter.drawArc(ring, 90 * 16, static_cast<int>(-360 * 16 * m_progress));
            painter.setPen(QPen(QColor(147, 197, 253, 245), penWidth, Qt::SolidLine, Qt::RoundCap));
            painter.drawArc(ring, static_cast<int>((90.0 - m_rotation) * 16.0), -62 * 16);
        } else {
            painter.setPen(QPen(QColor(248, 113, 113, 235), penWidth, Qt::SolidLine, Qt::RoundCap));
            painter.drawArc(ring, 0, 360 * 16);
        }

        QFont font = painter.font();
        font.setBold(true);
        font.setPointSize(std::clamp(side / 5, 12, 28));
        painter.setFont(font);
        painter.setPen(QColor(255, 255, 255, 245));
        const QString text = m_failed ? QStringLiteral("Failed") : QStringLiteral("%1%").arg(static_cast<int>(std::round(m_progress * 100.0)));
        painter.drawText(ring, Qt::AlignCenter, text);
    }

  private:
    QTimer m_spinTimer;
    double m_progress = 0.0;
    double m_rotation = 0.0;
    bool   m_failed = false;
};

class ThumbnailCard final : public QWidget {
  public:
    ThumbnailCard(const QSize& imageSize, QWidget* parent) : QWidget(parent) {
        const QSize content = imageSize.expandedTo(QSize(kThumbnailMinWidth, kThumbnailMinHeight));
        setFixedSize(content + QSize(2 * kCardPadding, 3 * kCardPadding + kCardActionHeight));
    }

    QRect contentRect() const {
        return rect().adjusted(kCardPadding, kCardPadding, -kCardPadding, -2 * kCardPadding - kCardActionHeight);
    }

    QRect actionRect() const {
        return QRect(kCardPadding, height() - kCardPadding - kCardActionHeight, width() - 2 * kCardPadding, kCardActionHeight);
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(kSurfaceEdge, 1.0));
        painter.setBrush(kSurface);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), kCardRadius, kCardRadius);
        painter.setPen(Qt::NoPen);
        painter.setBrush(kImageBackdrop);
        painter.drawRoundedRect(contentRect(), kImageRadius, kImageRadius);
    }
};

class ThumbnailImage final : public QWidget {
  public:
    ThumbnailImage(QPixmap pixmap, const char* hoverIcon, bool iconAlwaysVisible, QWidget* parent) :
        QWidget(parent), m_pixmap(std::move(pixmap)), m_hoverIcon(hoverIcon), m_iconAlwaysVisible(iconAlwaysVisible) {
        setCursor(Qt::PointingHandCursor);
        m_hoverAnimation.setDuration(120);
        m_hoverAnimation.setEasingCurve(QEasingCurve::OutCubic);
        m_hoverAnimation.setStartValue(0.0);
        m_hoverAnimation.setEndValue(1.0);
        connect(&m_hoverAnimation, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    }

    const QPixmap& pixmap() const {
        return m_pixmap;
    }

    void setHovered(bool hovered) {
        if (hovered == m_hovered)
            return;
        m_hovered = hovered;
        m_hoverAnimation.setDirection(hovered ? QAbstractAnimation::Forward : QAbstractAnimation::Backward);
        if (m_hoverAnimation.state() != QAbstractAnimation::Running)
            m_hoverAnimation.start();
    }

    void setBusy(bool busy) {
        m_busy = busy;
        setCursor(busy ? Qt::ArrowCursor : Qt::PointingHandCursor);
        update();
    }

  protected:
    void enterEvent(QEnterEvent*) override {
        setHovered(true);
    }

    void leaveEvent(QEvent*) override {
        setHovered(false);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QPainterPath outline;
        outline.addRoundedRect(QRectF(rect()), kImageRadius, kImageRadius);
        painter.drawPixmap(rect(), m_pixmap);
        if (m_busy)
            return;

        const double hover = m_hoverAnimation.currentValue().toDouble();
        painter.setOpacity(hover);
        painter.fillPath(outline, QColor(8, 11, 18, 90));
        painter.setPen(QPen(kAccent, 2.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), kImageRadius - 1, kImageRadius - 1);

        const double side = std::min(46.0, height() - 16.0);
        QRectF badge(0, 0, side, side);
        badge.moveCenter(QRectF(rect()).center());
        painter.setPen(Qt::NoPen);
        if (m_iconAlwaysVisible) {
            painter.setOpacity(1.0);
            painter.setBrush(QColor(12, 15, 23, 190));
            painter.drawEllipse(badge);
            drawIcon(painter, m_hoverIcon, badge.adjusted(side * 0.28, side * 0.28, -side * 0.28, -side * 0.28), Qt::white);
            painter.setOpacity(hover);
        }
        painter.setBrush(kAccent);
        painter.drawEllipse(badge);
        drawIcon(painter, m_hoverIcon, badge.adjusted(side * 0.28, side * 0.28, -side * 0.28, -side * 0.28), kImageBackdrop);
    }

  private:
    QPixmap           m_pixmap;
    const char*       m_hoverIcon;
    bool              m_iconAlwaysVisible = false;
    bool              m_hovered = false;
    bool              m_busy = false;
    QVariantAnimation m_hoverAnimation;
};

class DismissButton final : public QAbstractButton {
  public:
    explicit DismissButton(QWidget* parent) : QAbstractButton(parent) {
        setAccessibleName(QStringLiteral("Close"));
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setFixedSize(kDismissSize, kDismissSize);
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(underMouse() ? kDismissHover : kSurface);
        painter.drawEllipse(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0));
        QRectF icon(0, 0, 14, 14);
        icon.moveCenter(QRectF(rect()).center());
        drawIcon(painter, kCloseIcon, icon, Qt::white);
    }
};

namespace {

QPointF wheelGestureDelta(QWheelEvent* event) {
    QPointF delta = event->pixelDelta();
    if (delta.isNull())
        delta = QPointF(event->angleDelta()) / 8.0;
    if (event->phase() == Qt::NoScrollPhase)
        delta.setY(0.0);
    if (event->inverted())
        delta = -delta;
    return delta;
}

bool pathIsUnderDirectory(const QString& path, const QString& root) {
    if (path.isEmpty() || root.isEmpty())
        return false;

    const QString rootCanonical = QFileInfo(root).canonicalFilePath();
    const QFileInfo pathInfo(path);
    const QString pathCanonical = pathInfo.exists() ? pathInfo.canonicalFilePath() : QFileInfo(pathInfo.absolutePath()).canonicalFilePath();
    if (rootCanonical.isEmpty() || pathCanonical.isEmpty())
        return false;

    return pathCanonical == rootCanonical || pathCanonical.startsWith(rootCanonical + QLatin1Char('/'));
}

bool canOpenInEasyshot(const QString& path) {
    static const QStringList suffixes{"png", "jpg", "jpeg", "mp4", "webm", "mkv", "mov", "gif"};
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

bool canDeleteThumbnailPath(const QString& path, const QString& deleteRoot) {
    const QFileInfo info(path);
    if (path.isEmpty())
        return false;
    if (hyprcapture::ui::isPrivateRuntimePath(path))
        return true;
    if (!pathIsUnderDirectory(path, deleteRoot))
        return false;
    return !info.exists() || info.isFile();
}

int terminationPipe[2] = {-1, -1};

void requestTermination(int) {
    const char byte = 0;
    [[maybe_unused]] const auto written = write(terminationPipe[1], &byte, 1);
}

std::optional<QPoint> pointerPosition() {
    const QString hyprctl = hyprcapture::ui::trustedSystemProgram(QStringLiteral("hyprctl"));
    if (hyprctl.isEmpty())
        return std::nullopt;

    QProcess process;
    process.setProcessEnvironment(hyprcapture::ui::trustedProcessEnvironment());
    process.start(hyprctl, {QStringLiteral("cursorpos"), QStringLiteral("-j")});
    if (!process.waitForFinished(1000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return std::nullopt;

    const QJsonObject position = QJsonDocument::fromJson(process.readAllStandardOutput()).object();
    if (!position.contains("x") || !position.contains("y"))
        return std::nullopt;
    return QPoint(position["x"].toInt(), position["y"].toInt());
}

QPixmap pixmapForThumbnail(QPixmap pixmap, qreal devicePixelRatio) {
    const QSize bounds = QSizeF(kThumbnailMaxWidth * devicePixelRatio, kThumbnailMaxHeight * devicePixelRatio).toSize();
    if (pixmap.width() > bounds.width() || pixmap.height() > bounds.height())
        pixmap = pixmap.scaled(bounds, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    pixmap.setDevicePixelRatio(devicePixelRatio);

    QPixmap rounded(pixmap.size());
    rounded.setDevicePixelRatio(devicePixelRatio);
    rounded.fill(Qt::transparent);
    QPainter painter(&rounded);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::black);
    painter.drawRoundedRect(QRectF(QPointF(), pixmap.deviceIndependentSize()), kImageRadius, kImageRadius);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.drawPixmap(0, 0, pixmap);
    return rounded;
}

QIcon iconFromGIcon(GIcon* icon) {
    if (!icon || !G_IS_THEMED_ICON(icon))
        return {};

    const char* const* names = g_themed_icon_get_names(G_THEMED_ICON(icon));
    if (!names)
        return {};

    for (int i = 0; names[i]; ++i) {
        const QIcon themed = QIcon::fromTheme(QString::fromUtf8(names[i]));
        if (!themed.isNull())
            return themed;
    }
    return {};
}

void appendAppInfo(std::vector<OpenWithApp>& apps, GAppInfo* app) {
    if (!app || apps.size() >= kMaxOpenWithApps)
        return;

    const char* id = g_app_info_get_id(app);
    if (!id || !*id)
        return;

    const QString appId = QString::fromUtf8(id);
    if (std::any_of(apps.begin(), apps.end(), [&appId](const OpenWithApp& existing) { return existing.id == appId; }))
        return;

    const char* displayName = g_app_info_get_display_name(app);
    if (!displayName || !*displayName)
        displayName = g_app_info_get_name(app);
    apps.push_back({.id = appId, .name = QString::fromUtf8(displayName ? displayName : id), .icon = iconFromGIcon(g_app_info_get_icon(app))});
}

std::vector<OpenWithApp> openWithAppsForPath(const QString& path) {
    std::vector<OpenWithApp> apps;
    const QString canonical = QFileInfo(path).canonicalFilePath();
    if (canonical.isEmpty())
        return apps;

    GFile* file = g_file_new_for_path(QFile::encodeName(canonical).constData());
    if (!file)
        return apps;

    GError* error = nullptr;
    GFileInfo* info = g_file_query_info(file, G_FILE_ATTRIBUTE_STANDARD_CONTENT_TYPE, G_FILE_QUERY_INFO_NONE, nullptr, &error);
    if (error) {
        g_error_free(error);
        error = nullptr;
    }

    const char* contentType = info ? g_file_info_get_content_type(info) : nullptr;
    if (contentType && *contentType) {
        GAppInfo* defaultApp = g_app_info_get_default_for_type(contentType, false);
        appendAppInfo(apps, defaultApp);
        if (defaultApp)
            g_object_unref(defaultApp);

        GList* allApps = g_app_info_get_all_for_type(contentType);
        for (GList* node = allApps; node && apps.size() < kMaxOpenWithApps; node = node->next)
            appendAppInfo(apps, G_APP_INFO(node->data));
        g_list_free_full(allApps, g_object_unref);
    }

    if (info)
        g_object_unref(info);
    g_object_unref(file);
    return apps;
}

} // namespace

ResultThumbnail::ResultThumbnail(const QPixmap& pixmap,
                                 QString path,
                                 QString restoreClipboardPath,
                                 QString deleteRoot,
                                 int timeoutMs,
                                 bool recording,
                                 QWidget* parent)
    : QWidget(parent), m_path(std::move(path)), m_restoreClipboardPath(std::move(restoreClipboardPath)), m_deleteRoot(std::move(deleteRoot)), m_recording(recording) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint);
    setFocusPolicy(Qt::NoFocus);
    setObjectName("thumbnail");
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_StyledBackground);

    setStyleSheet(QStringLiteral(R"(
        #thumbnail { background: transparent; border: none; }
        #thumbnailCopyPath { color: %1; background: rgba(255,255,255,14); border: none; border-radius: %3px; font-size: 13px; font-weight: 500; }
        #thumbnailCopyPath:hover { color: white; background: rgba(255,255,255,32); }
        #thumbnailCopyPath:pressed { background: rgba(255,255,255,20); }
        #thumbnailCopyPath[copied="true"] { color: %4; }
        #thumbnailMenu, #thumbnailOpenWithMenu { background: %2; border: 1px solid rgba(255,255,255,36); border-radius: 12px; }
        #thumbnailMenu QPushButton, #thumbnailOpenWithMenu QPushButton { color: %1; background: transparent; padding: 7px 10px; border: none; border-radius: 7px; text-align: left; }
        #thumbnailMenu QPushButton:hover, #thumbnailOpenWithMenu QPushButton:hover { color: white; background: rgba(255,255,255,28); }
    )").arg(kText.name(), kSurface.name()).arg(kImageRadius).arg(kConfirm.name()));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kCardShadow, kCardShadow, kCardShadow, kCardShadow);
    layout->setSpacing(6);

    m_menuShell = new QWidget(this);
    m_menuShell->setObjectName("thumbnailMenuShell");
    auto* shellLayout = new QHBoxLayout(m_menuShell);
    shellLayout->setContentsMargins(0, 0, 0, 0);
    shellLayout->setSpacing(6);

    m_menuPanel = new QWidget(m_menuShell);
    m_menuPanel->setObjectName("thumbnailMenu");
    m_menuPanel->setAttribute(Qt::WA_StyledBackground);
    auto* menuLayout = new QVBoxLayout(m_menuPanel);
    menuLayout->setContentsMargins(6, 6, 6, 6);
    menuLayout->setSpacing(2);
    const auto addAction = [&](const QString& text, auto callback, bool hideMenu = true, const QIcon& icon = {}) {
        auto* buttonWidget = new QPushButton(text, m_menuPanel);
        if (!icon.isNull())
            buttonWidget->setIcon(icon);
        connect(buttonWidget, &QPushButton::clicked, this, [this, hideMenu, callback = std::move(callback)]() mutable {
            if (hideMenu)
                setMenuVisible(false);
            callback();
        });
        menuLayout->addWidget(buttonWidget);
    };
    addAction("Open", [this] {
        if (!m_path.isEmpty() && openPath(m_path))
            close();
    });
    if (canOpenInEasyshot(m_path)) {
        addAction(m_recording ? "Trim" : "Annotate", [this] {
            if (openInEasyshot(m_path))
                close();
        });
    }
    addAction("Open with", [this] {
        if (m_openWithPanel)
            m_openWithPanel->setVisible(!m_openWithPanel->isVisible());
        applyLayerSize();
    }, false);
    addAction(m_recording ? "Copy file" : "Copy image", [this] {
        if (m_recording)
            hyprcapture::ui::copyFileUrlToClipboard(m_path);
        else
            hyprcapture::ui::copyImageFileToClipboardDetached(m_path);
    });
    addAction("Show in folder", [this] {
        if (!m_path.isEmpty())
            openPath(QFileInfo(m_path).absolutePath());
    });
    if (canDeleteThumbnailPath(m_path, m_deleteRoot))
        addAction("Delete", [this] { deleteAndClose(); });
    addAction("Close", [this] { close(); });
    m_menuPanel->setFixedSize(m_menuPanel->sizeHint());

    m_openWithPanel = new QWidget(m_menuShell);
    m_openWithPanel->setObjectName("thumbnailOpenWithMenu");
    m_openWithPanel->setAttribute(Qt::WA_StyledBackground);
    auto* openWithLayout = new QVBoxLayout(m_openWithPanel);
    openWithLayout->setContentsMargins(6, 6, 6, 6);
    openWithLayout->setSpacing(2);
    for (const auto& app : openWithAppsForPath(m_path)) {
        auto* appButton = new QPushButton(app.name, m_openWithPanel);
        if (!app.icon.isNull())
            appButton->setIcon(app.icon);
        connect(appButton, &QPushButton::clicked, this, [this, appId = app.id] {
            setMenuVisible(false);
            if (openWithApp(appId, m_path))
                close();
        });
        openWithLayout->addWidget(appButton);
    }
    auto* otherButton = new QPushButton("Other applications...", m_openWithPanel);
    connect(otherButton, &QPushButton::clicked, this, [this] {
        setMenuVisible(false);
        if (!m_path.isEmpty() && openWithPortal(m_path))
            close();
    });
    openWithLayout->addWidget(otherButton);
    m_openWithPanel->hide();
    m_menuShell->hide();

    const QPoint pointer = pointerPosition().value_or(QGuiApplication::primaryScreen()->geometry().bottomRight());
    QScreen* const pointerScreen = QGuiApplication::screenAt(pointer);
    QScreen* const targetScreen = pointerScreen ? pointerScreen : QGuiApplication::primaryScreen();

    const QPixmap thumbnailPixmap = pixmapForThumbnail(pixmap, targetScreen->devicePixelRatio());
    const QSize imageSize = thumbnailPixmap.deviceIndependentSize().toSize();
    m_card = new ThumbnailCard(imageSize, this);
    QRect imageRect(QPoint(0, 0), imageSize);
    imageRect.moveCenter(m_card->contentRect().center());

    m_swipeBackdrop = new SwipeBackdrop(m_card);
    m_swipeBackdrop->setGeometry(imageRect);

    m_image = new ThumbnailImage(thumbnailPixmap, m_recording ? kPlayIcon : kPencilIcon, m_recording, m_card);
    m_image->setAccessibleName(m_recording ? QStringLiteral("Open recording") : QStringLiteral("Edit screenshot"));
    m_image->setGeometry(imageRect);
    m_transcodeOverlay = new TranscodeProgressOverlay(m_image);
    m_transcodeOverlay->setGeometry(m_image->rect());
    m_transcodeOverlay->hide();
    m_imageOrigin = m_image->pos();

    auto* dismissButton = new DismissButton(m_card);
    dismissButton->move(m_card->contentRect().right() - kDismissSize - 5, m_card->contentRect().top() + 6);
    connect(dismissButton, &QAbstractButton::clicked, this, &QWidget::close);

    m_copyPathButton = new QPushButton(m_card);
    m_copyPathButton->setObjectName("thumbnailCopyPath");
    m_copyPathButton->setFocusPolicy(Qt::NoFocus);
    m_copyPathButton->setCursor(Qt::PointingHandCursor);
    m_copyPathButton->setIconSize(QSize(15, 15));
    m_copyPathButton->setGeometry(m_card->actionRect());
    showPathCopied(false);
    connect(m_copyPathButton, &QPushButton::clicked, this, [this] {
        if (!hyprcapture::ui::copyTextToClipboard(m_path))
            return;
        showPathCopied(true);
        m_copyFeedbackTimer.start(kCopyFeedbackMs);
    });
    m_copyFeedbackTimer.setSingleShot(true);
    connect(&m_copyFeedbackTimer, &QTimer::timeout, this, [this] { showPathCopied(false); });

    const auto placement = hyprcapture::ui::placeThumbnail(pointer - targetScreen->geometry().topLeft(), targetScreen->size(), m_card->size());
    const Qt::Alignment horizontal = placement.anchorRight ? Qt::AlignRight : Qt::AlignLeft;
    const Qt::Alignment vertical = placement.anchorBottom ? Qt::AlignBottom : Qt::AlignTop;
    shellLayout->addWidget(m_menuPanel, 0, vertical);
    shellLayout->insertWidget(placement.anchorRight ? 0 : 1, m_openWithPanel, 0, vertical);
    layout->addWidget(m_card, 0, horizontal);
    layout->insertWidget(placement.anchorBottom ? 0 : 1, m_menuShell, 0, horizontal);

    adjustSize();
    winId();
    if (auto* layerWindow = LayerShellQt::Window::get(windowHandle())) {
        windowHandle()->setScreen(targetScreen);
        layerWindow->setScreen(targetScreen);
        layerWindow->setScope("hyprcapture-thumbnail");
        layerWindow->setLayer(LayerShellQt::Window::LayerOverlay);
        layerWindow->setAnchors(LayerShellQt::Window::Anchors{placement.anchorRight ? LayerShellQt::Window::AnchorRight : LayerShellQt::Window::AnchorLeft} |
                                (placement.anchorBottom ? LayerShellQt::Window::AnchorBottom : LayerShellQt::Window::AnchorTop));
        const QMargins shadow(placement.anchorRight ? 0 : kCardShadow, placement.anchorBottom ? 0 : kCardShadow, placement.anchorRight ? kCardShadow : 0, placement.anchorBottom ? kCardShadow : 0);
        layerWindow->setMargins(placement.margins - shadow);
        layerWindow->setExclusiveZone(-1);
        layerWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        layerWindow->setActivateOnShow(false);
        layerWindow->setDesiredSize(size());
    }
    updateInputRegion();

    if (pipe2(terminationPipe, O_CLOEXEC | O_NONBLOCK) == 0) {
        connect(new QSocketNotifier(terminationPipe[0], QSocketNotifier::Read, this), &QSocketNotifier::activated, this, &QWidget::close);
        std::signal(SIGTERM, requestTermination);
        sigset_t termination;
        sigemptyset(&termination);
        sigaddset(&termination, SIGTERM);
        pthread_sigmask(SIG_UNBLOCK, &termination, nullptr);
    }

    m_closeTimer.setSingleShot(true);
    connect(&m_closeTimer, &QTimer::timeout, this, &QWidget::close);
    startCloseTimer(timeoutMs);

    m_swipeResetTimer.setSingleShot(true);
    connect(&m_swipeResetTimer, &QTimer::timeout, this, &ResultThumbnail::resetSwipe);
}

void ResultThumbnail::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 6));
    const QRectF card = QRectF(m_card->geometry()).translated(0, 3);
    for (int spread = kCardShadow - 3; spread > 0; --spread)
        painter.drawRoundedRect(card.adjusted(-spread, -spread, spread, spread), kCardRadius + spread, kCardRadius + spread);
}

void ResultThumbnail::closeEvent(QCloseEvent* event) {
    QWidget::closeEvent(event);
    hyprcapture::ui::discardClipboardSnapshot(m_restoreClipboardPath);
    m_restoreClipboardPath.clear();
    qApp->quit();
}

void ResultThumbnail::mousePressEvent(QMouseEvent* event) {
    if (m_transcodeProgressActive)
        return;
    if (event->button() != Qt::LeftButton)
        return;

    m_dragMoved = false;
    m_draggingFile = false;
    m_pressGlobal = event->globalPosition().toPoint();
}

void ResultThumbnail::mouseMoveEvent(QMouseEvent* event) {
    if (m_transcodeProgressActive)
        return;
    if (!(event->buttons() & Qt::LeftButton) || m_draggingFile)
        return;

    const QPoint current = event->globalPosition().toPoint();
    const QPoint delta = current - m_pressGlobal;
    if (delta.manhattanLength() <= QGuiApplication::styleHints()->startDragDistance())
        return;

    m_dragMoved = true;
    startFileDrag();
}

void ResultThumbnail::mouseReleaseEvent(QMouseEvent* event) {
    if (m_transcodeProgressActive)
        return;
    if (event->button() != Qt::LeftButton || m_dragMoved || m_path.isEmpty())
        return;
    if (canOpenInEasyshot(m_path) ? openInEasyshot(m_path) : openPath(m_path))
        close();
}

void ResultThumbnail::contextMenuEvent(QContextMenuEvent* event) {
    event->accept();
    if (m_transcodeProgressActive)
        return;
    toggleMenu();
}

void ResultThumbnail::wheelEvent(QWheelEvent* event) {
    if (m_transcodeProgressActive)
        return;
    if (m_swipeCompleting)
        return;

    const QPointF delta = wheelGestureDelta(event);
    if (delta.manhattanLength() <= 0.0)
        return;

    m_closeTimer.stop();
    m_swipeResetTimer.stop();
    m_swipeOffset += delta;
    const int imageWidth = m_image ? m_image->width() : m_card->width();
    const int imageHeight = m_image ? m_image->height() : m_card->height();

    if (std::abs(m_swipeOffset.x()) >= std::abs(m_swipeOffset.y())) {
        m_swipeOffset.setX(std::clamp(m_swipeOffset.x(), 0.0, static_cast<double>(m_card->width() + 80)));
        m_swipeOffset.setY(0.0);
    } else {
        m_swipeOffset.setX(0.0);
        m_swipeOffset.setY(std::clamp(m_swipeOffset.y(), 0.0, static_cast<double>(m_card->height() + 80)));
    }
    updateSwipeVisual();
    event->accept();

    if (m_swipeOffset.x() >= std::min(kSwipeCloseThreshold, imageWidth * 0.55))
        animateSwipeOut(SwipeAction::Close);
    else if (canDeleteThumbnailPath(m_path, m_deleteRoot) && m_swipeOffset.y() >= std::min(kSwipeDeleteThreshold, imageHeight * 0.55))
        animateSwipeOut(SwipeAction::Delete);
    else
        m_swipeResetTimer.start(180);
}

bool ResultThumbnail::openPath(const QString& path) {
    QProcess process;
    auto environment = hyprcapture::ui::trustedProcessEnvironment();
    environment.remove("QT_WAYLAND_SHELL_INTEGRATION");
    process.setProcessEnvironment(environment);
    const QString program = hyprcapture::ui::trustedSystemProgram(QStringLiteral("xdg-open"));
    if (program.isEmpty())
        return false;
    process.setProgram(program);
    process.setArguments({path});
    return process.startDetached();
}

bool ResultThumbnail::openInEasyshot(const QString& path) {
    const QString canonical = QFileInfo(path).canonicalFilePath();
    if (canonical.isEmpty())
        return false;

    const QString easyshot = hyprcapture::ui::trustedSystemProgram(QStringLiteral("easyshot"));
    if (easyshot.isEmpty())
        return false;

    QProcess process;
    process.setProcessEnvironment(hyprcapture::ui::trustedProcessEnvironment());
    process.setProgram(easyshot);
    process.setArguments({QStringLiteral("open"), canonical});
    return process.startDetached();
}

bool ResultThumbnail::openWithPortal(const QString& path) {
    const QString canonical = QFileInfo(path).canonicalFilePath();
    if (canonical.isEmpty())
        return false;

    QFile file(canonical);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    QVariantMap options;
    options.insert(QStringLiteral("ask"), true);

    QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"),
                                                          QStringLiteral("/org/freedesktop/portal/desktop"),
                                                          QStringLiteral("org.freedesktop.portal.OpenURI"),
                                                          QStringLiteral("OpenFile"));
    message << QString{} << QVariant::fromValue(QDBusUnixFileDescriptor(file.handle())) << options;

    const QDBusMessage reply = QDBusConnection::sessionBus().call(message, QDBus::Block, 1000);
    return reply.type() == QDBusMessage::ReplyMessage;
}

bool ResultThumbnail::openWithApp(const QString& appId, const QString& path) {
    const QString canonical = QFileInfo(path).canonicalFilePath();
    if (appId.isEmpty() || canonical.isEmpty())
        return false;

    GDesktopAppInfo* app = g_desktop_app_info_new(appId.toUtf8().constData());
    if (!app)
        return false;

    GFile* file = g_file_new_for_path(QFile::encodeName(canonical).constData());
    if (!file) {
        g_object_unref(app);
        return false;
    }

    GList* files = g_list_append(nullptr, file);
    GAppLaunchContext* context = g_app_launch_context_new();
    g_app_launch_context_unsetenv(context, "QT_WAYLAND_SHELL_INTEGRATION");
    GError* error = nullptr;
    const bool launched = g_app_info_launch(G_APP_INFO(app), files, context, &error);
    if (error)
        g_error_free(error);
    g_list_free(files);
    g_object_unref(context);
    g_object_unref(file);
    g_object_unref(app);
    return launched;
}

void ResultThumbnail::toggleMenu() {
    m_closeTimer.stop();
    setMenuVisible(!m_menuShell->isVisible());
}

void ResultThumbnail::setMenuVisible(bool visible) {
    if (m_menuShell)
        m_menuShell->setVisible(visible);
    if (m_openWithPanel && !visible)
        m_openWithPanel->hide();
    applyLayerSize();
    if (!visible && m_closeTimer.interval() > 0)
        m_closeTimer.start();
}

void ResultThumbnail::applyLayerSize() {
    adjustSize();
    if (auto* layerWindow = LayerShellQt::Window::get(windowHandle()))
        layerWindow->setDesiredSize(size());
    updateInputRegion();
}

void ResultThumbnail::updateInputRegion() {
    layout()->setGeometry(rect());
    QRegion region(m_card->geometry());
    if (m_menuShell->isVisibleTo(this))
        region += m_menuShell->geometry();
    windowHandle()->setMask(region);
}

void ResultThumbnail::showPathCopied(bool copied) {
    m_copyPathButton->setProperty("copied", copied);
    m_copyPathButton->setText(copied ? QStringLiteral(" Copied") : QStringLiteral(" Copy path"));
    m_copyPathButton->setIcon(buttonIcon(copied ? kCheckIcon : kCopyIcon, 15, copied ? kConfirm : kText, devicePixelRatio()));
    m_copyPathButton->style()->unpolish(m_copyPathButton);
    m_copyPathButton->style()->polish(m_copyPathButton);
}

void ResultThumbnail::updateSwipeVisual() {
    if (!m_image || !m_swipeBackdrop)
        return;

    m_image->move(m_imageOrigin + QPoint(static_cast<int>(std::round(m_swipeOffset.x())), static_cast<int>(std::round(m_swipeOffset.y()))));
    m_swipeBackdrop->setDeleteProgress(m_swipeOffset.y() / std::min(kSwipeDeleteThreshold, m_image->height() * 0.55));
}

void ResultThumbnail::resetSwipe() {
    if (m_swipeCompleting || !m_image)
        return;

    auto* animation = new QPropertyAnimation(m_image, "pos", this);
    animation->setDuration(160);
    animation->setStartValue(m_image->pos());
    animation->setEndValue(m_imageOrigin);
    animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(animation, &QPropertyAnimation::finished, this, [this] {
        m_swipeOffset = {};
        if (m_swipeBackdrop)
            m_swipeBackdrop->setDeleteProgress(0.0);
        if (m_closeTimer.interval() > 0)
            m_closeTimer.start();
    });
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

void ResultThumbnail::animateSwipeOut(SwipeAction action) {
    if (m_swipeCompleting || !m_image || !m_card)
        return;

    m_swipeCompleting = true;
    m_swipeResetTimer.stop();
    m_closeTimer.stop();

    const QPoint target = action == SwipeAction::Close ? QPoint(m_card->width() + 24, m_imageOrigin.y()) : QPoint(m_imageOrigin.x(), m_card->height() + 24);
    auto* animation = new QPropertyAnimation(m_image, "pos", this);
    animation->setDuration(190);
    animation->setStartValue(m_image->pos());
    animation->setEndValue(target);
    animation->setEasingCurve(QEasingCurve::InCubic);
    connect(animation, &QPropertyAnimation::finished, this, [this, action] {
        if (action == SwipeAction::Delete)
            deleteAndClose();
        else
            close();
    });
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

void ResultThumbnail::deleteAndClose() {
    if (!canDeleteThumbnailPath(m_path, m_deleteRoot))
        return;
    if (!QFile::remove(m_path))
        return;

    restoreClipboard();
    close();
}

void ResultThumbnail::restoreClipboard() const {
    hyprcapture::ui::restoreClipboardSnapshot(m_restoreClipboardPath);
}

void ResultThumbnail::startFileDrag() {
    if (m_transcodeProgressActive)
        return;
    if (m_path.isEmpty())
        return;

    m_draggingFile = true;
    m_closeTimer.stop();

    auto* drag = new QDrag(this);
    auto* mimeData = new QMimeData;
    mimeData->setUrls({QUrl::fromLocalFile(m_path)});

    const auto currentPixmap = m_image->pixmap();
    if (!currentPixmap.isNull()) {
        if (!m_recording)
            mimeData->setImageData(QImage(m_path));
        drag->setPixmap(currentPixmap.scaled(180, 120, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        drag->setHotSpot(QPoint(drag->pixmap().width() / 2, drag->pixmap().height() / 2));
    }

    drag->setMimeData(mimeData);
    const auto action = drag->exec(Qt::CopyAction, Qt::CopyAction);
    m_draggingFile = false;
    if (action != Qt::IgnoreAction)
        close();
}

void ResultThumbnail::enterEvent(QEnterEvent*) {
    m_closeTimer.stop();
    setKeyboardEnabled(true);
}

void ResultThumbnail::leaveEvent(QEvent*) {
    m_image->setHovered(false);
    setKeyboardEnabled(false);
    if (m_closeTimer.interval() > 0)
        m_closeTimer.start();
}

void ResultThumbnail::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape || (event->key() == Qt::Key_W && event->modifiers() == Qt::ControlModifier))
        close();
    else
        event->ignore();
}

void ResultThumbnail::setKeyboardEnabled(bool enabled) {
    if (auto* layerWindow = LayerShellQt::Window::get(windowHandle()))
        layerWindow->setKeyboardInteractivity(enabled ? LayerShellQt::Window::KeyboardInteractivityOnDemand : LayerShellQt::Window::KeyboardInteractivityNone);
    update();
}

void ResultThumbnail::setTranscodeProgress(double progress) {
    m_transcodeProgressActive = true;
    m_image->setBusy(true);
    m_copyPathButton->setEnabled(false);
    setMenuVisible(false);
    m_closeTimer.stop();
    if (m_transcodeOverlay)
        m_transcodeOverlay->setProgress(progress);
}

void ResultThumbnail::finishTranscodeProgress(bool success, int timeoutMs) {
    m_transcodeProgressActive = !success;
    m_image->setBusy(!success);
    m_copyPathButton->setEnabled(success);
    if (m_transcodeOverlay)
        m_transcodeOverlay->finish(success);
    startCloseTimer(timeoutMs);
}

void ResultThumbnail::startCloseTimer(int timeoutMs) {
    m_closeTimer.stop();
    if (timeoutMs > 0) {
        m_closeTimer.setInterval(timeoutMs);
        m_closeTimer.start();
    }
}
