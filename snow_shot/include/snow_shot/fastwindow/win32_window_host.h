// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_WIN32_WINDOW_HOST_H
#define SNOW_SHOT_FASTWINDOW_WIN32_WINDOW_HOST_H

#include "snow_shot/fastwindow/fw_args.h"
#include "snow_shot/fastwindow/window_bounds.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>

class QMainWindow;

namespace snow_shot::fastwindow {

class Win32WindowHost final : public QObject {
    Q_OBJECT

  public:
    Win32WindowHost(FwArgs fwArgs, QString boundsPath, std::function<void()> onShutdownRequested,
                    QObject* parent = nullptr);
    ~Win32WindowHost() override;

    void attach(QMainWindow* window);
    void showAndFocus();
    void hideOffscreenNoAnim(bool reportToHost);
    void hideToTray();
    void flushBounds(bool reportToHost);
    void reapplyWindowAttributes();
    void markShuttingDown();

    [[nodiscard]] bool isWindowVisible() const;
    [[nodiscard]] static QVector<MonitorRect> getMonitorRects();
    [[nodiscard]] static bool isProcessFocused();

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

  private:
    class TaskbarCreatedFilter;

    [[nodiscard]] bool shouldAutoHideOnBlur() const;
    [[nodiscard]] bool shouldStayOnTop() const;
    void captureCurrentBounds();
    void persistAndReportBounds(bool reportToHost);
    void scheduleBlurAutoHide();
    void handleBlurTimeout();

    FwArgs m_fwArgs;
    QString m_boundsPath;
    std::function<void()> m_onShutdownRequested;
    QPointer<QMainWindow> m_window;
    std::optional<WindowBounds> m_lastValidBounds;
    std::optional<PersistedWindowBounds> m_lastPersisted;
    bool m_isMaximized = false;
    bool m_pendingRestoreMaximized = false;
    bool m_hiddenOffscreen = false;
    bool m_applyingBounds = false;
    bool m_shuttingDown = false;
    QTimer m_blurHideTimer;
    QTimer m_boundsSyncTimer;
    std::unique_ptr<TaskbarCreatedFilter> m_taskbarFilter;
};

} // namespace snow_shot::fastwindow

#endif // SNOW_SHOT_FASTWINDOW_WIN32_WINDOW_HOST_H
