#pragma once

#include <QPoint>
#include <QPointF>
#include <QTimer>
#include <QWidget>

class QPixmap;
class QPushButton;
class QWidget;
class SwipeBackdrop;
class ThumbnailCard;
class ThumbnailImage;
class TranscodeProgressOverlay;

class ResultThumbnail final : public QWidget {
    Q_OBJECT

  public:
    ResultThumbnail(const QPixmap& pixmap,
                    QString path,
                    QString restoreClipboardPath,
                    QString deleteRoot,
                    int timeoutMs,
                    bool recording = false,
                    QWidget* parent = nullptr);
    void setTranscodeProgress(double progress);
    void finishTranscodeProgress(bool success, int timeoutMs);

  protected:
    void paintEvent(QPaintEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

  private:
    enum class SwipeAction { Close, Delete };

    bool openPath(const QString& path);
    bool openInEasyshot(const QString& path);
    bool openWithPortal(const QString& path);
    bool openWithApp(const QString& appId, const QString& path);
    void toggleMenu();
    void setMenuVisible(bool visible);
    void applyLayerSize();
    void updateInputRegion();
    void setKeyboardEnabled(bool enabled);
    void showPathCopied(bool copied);
    void startFileDrag();
    void updateSwipeVisual();
    void resetSwipe();
    void animateSwipeOut(SwipeAction action);
    void deleteAndClose();
    void restoreClipboard() const;
    void startCloseTimer(int timeoutMs);

    QString m_path;
    QString m_restoreClipboardPath;
    QString m_deleteRoot;
    bool    m_recording = false;
    ThumbnailCard* m_card = nullptr;
    SwipeBackdrop* m_swipeBackdrop = nullptr;
    TranscodeProgressOverlay* m_transcodeOverlay = nullptr;
    ThumbnailImage* m_image = nullptr;
    QPushButton* m_copyPathButton = nullptr;
    QWidget* m_menuShell = nullptr;
    QWidget* m_menuPanel = nullptr;
    QWidget* m_openWithPanel = nullptr;
    QPoint  m_pressGlobal;
    QPoint  m_imageOrigin;
    QPointF m_swipeOffset;
    bool    m_dragMoved = false;
    bool    m_draggingFile = false;
    bool    m_swipeCompleting = false;
    bool    m_transcodeProgressActive = false;
    QTimer  m_closeTimer;
    QTimer  m_swipeResetTimer;
    QTimer  m_copyFeedbackTimer;
};
