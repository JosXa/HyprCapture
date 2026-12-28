#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include <functional>

class RecordingIndicator final : public QWidget {
  public:
    RecordingIndicator(const QString& monitor, const QPoint& position, std::function<void()> stopRecording);

  protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

  private:
    QString elapsedText() const;

    std::function<void()> m_stopRecording;
    QElapsedTimer         m_elapsed;
    QTimer                m_tick;
};
