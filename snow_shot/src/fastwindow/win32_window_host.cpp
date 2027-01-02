// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/fastwindow/win32_window_host.h"

#include "snow_shot/fastwindow/atomic_io.h"
#include "win32_native_ops.h"

#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QJsonObject>
#include <QMainWindow>
#include <QScopedValueRollback>
#include <QVariant>

#include <utility>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace snow_shot::fastwindow {
namespace {

constexpr int kBlurAutoHideDelayMs = 120;
constexpr int kBoundsSyncDebounceMs = 350;

} // namespace

class Win32WindowHost::TaskbarCreatedFilter final : public QAbstractNativeEventFilter {
  public:
    explicit TaskbarCreatedFilter(Win32WindowHost* host)
#ifdef Q_OS_WIN
        : m_host(host)
#endif
    {
#ifdef Q_OS_WIN
        m_taskbarCreatedMessage = RegisterWindowMessageW(L"TaskbarCreated");
#else
        static_cast<void>(host);
#endif
    }

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override {
        static_cast<void>(result);
#ifdef Q_OS_WIN
        if (m_host != nullptr && m_taskbarCreatedMessage != 0U &&
            eventType == "windows_generic_MSG" && message != nullptr) {
            const auto* msg = static_cast<const MSG*>(message);
            if (msg->message == m_taskbarCreatedMessage) {
                m_host->reapplyWindowAttributes();
            }
        }
#else
        static_cast<void>(eventType);
        static_cast<void>(message);
#endif
        return false;
    }

  private:
#ifdef Q_OS_WIN
    Win32WindowHost* m_host = nullptr;
    UINT m_taskbarCreatedMessage = 0;
#endif
};

Win32WindowHost::Win32WindowHost(FwArgs fwArgs, QString boundsPath,
                                 std::function<void()> onShutdownRequested, QObject* parent)
    : QObject(parent), m_fwArgs(std::move(fwArgs)), m_boundsPath(std::move(boundsPath)),
      m_onShutdownRequested(std::move(onShutdownRequested)) {
    m_blurHideTimer.setSingleShot(true);
    m_blurHideTimer.setInterval(kBlurAutoHideDelayMs);
    connect(&m_blurHideTimer, &QTimer::timeout, this, &Win32WindowHost::handleBlurTimeout);

    m_boundsSyncTimer.setSingleShot(true);
    m_boundsSyncTimer.setInterval(kBoundsSyncDebounceMs);
    connect(&m_boundsSyncTimer, &QTimer::timeout, this,
            [this]() { persistAndReportBounds(m_fwArgs.launched); });
}

Win32WindowHost::~Win32WindowHost() {
    m_blurHideTimer.stop();
    m_boundsSyncTimer.stop();
    if (m_taskbarFilter && QCoreApplication::instance() != nullptr) {
        QCoreApplication::instance()->removeNativeEventFilter(m_taskbarFilter.get());
    }
    if (m_window) {
        m_window->removeEventFilter(this);
    }
}

void Win32WindowHost::attach(QMainWindow* window) {
    if (window == nullptr) {
        return;
    }
    m_window = window;
    m_window->setProperty("snowFastWindowManagedGeometry", true);
    m_window->installEventFilter(this);

    if (auto* guiApp = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        connect(guiApp, &QGuiApplication::applicationStateChanged, this,
                [this](Qt::ApplicationState state) {
                    if (state == Qt::ApplicationInactive) {
                        scheduleBlurAutoHide();
                    } else if (state == Qt::ApplicationActive) {
                        m_blurHideTimer.stop();
                    }
                });
        m_taskbarFilter = std::make_unique<TaskbarCreatedFilter>(this);
        guiApp->installNativeEventFilter(m_taskbarFilter.get());
    }

    static_cast<void>(m_window->winId());
    const auto currentBounds = detail::readWindowPhysicalBounds(m_window.data());
    const auto persisted = loadPersistedWindowBounds(m_boundsPath);
    m_lastPersisted = persisted;
    const StartupBoundsPlan plan =
        resolveStartupBounds(m_fwArgs, persisted, getMonitorRects(), currentBounds);
    m_lastValidBounds = plan.bounds;
    m_isMaximized = plan.maximize;
    m_pendingRestoreMaximized = plan.maximize;

    reapplyWindowAttributes();
}

void Win32WindowHost::showAndFocus() {
    if (!m_window) {
        return;
    }
    m_blurHideTimer.stop();
    const QScopedValueRollback<bool> guard(m_applyingBounds, true);
    m_hiddenOffscreen = false;

    const bool restoreMaximized = std::exchange(m_pendingRestoreMaximized, false);
    detail::showAndFocusWindowNative(m_window.data(), m_lastValidBounds, restoreMaximized,
                                     m_fwArgs.launched, shouldStayOnTop());
}

void Win32WindowHost::hideOffscreenNoAnim(bool reportToHost) {
    if (!m_window) {
        return;
    }
    m_blurHideTimer.stop();
    m_boundsSyncTimer.stop();
    captureCurrentBounds();
    persistAndReportBounds(reportToHost);

    const QScopedValueRollback<bool> guard(m_applyingBounds, true);
    m_hiddenOffscreen = true;
    detail::hideWindowOffscreenNative(m_window.data());
}

void Win32WindowHost::hideToTray() {
    hideOffscreenNoAnim(false);
}

void Win32WindowHost::flushBounds(bool reportToHost) {
    m_boundsSyncTimer.stop();
    captureCurrentBounds();
    persistAndReportBounds(reportToHost);
}

void Win32WindowHost::reapplyWindowAttributes() {
    detail::applyWindowAttributesNative(m_window.data(), m_fwArgs.launched, shouldStayOnTop());
}

void Win32WindowHost::markShuttingDown() {
    m_shuttingDown = true;
    m_blurHideTimer.stop();
    m_boundsSyncTimer.stop();
}

bool Win32WindowHost::isWindowVisible() const {
    return m_window && m_window->isVisible() && !m_hiddenOffscreen;
}

QVector<MonitorRect> Win32WindowHost::getMonitorRects() {
    return detail::enumerateMonitorsNative();
}

bool Win32WindowHost::isProcessFocused() {
    return detail::isCurrentProcessForegroundNative();
}

bool Win32WindowHost::eventFilter(QObject* watched, QEvent* event) {
    if (watched != m_window || event == nullptr) {
        return false;
    }
    switch (event->type()) {
    case QEvent::Close:
        if (!m_shuttingDown) {
            flushBounds(m_fwArgs.launched);
            event->ignore();
            if (m_fwArgs.launched) {
                if (m_onShutdownRequested) {
                    m_onShutdownRequested();
                }
            } else {
                hideToTray();
            }
            return true;
        }
        return false;
    case QEvent::Show:
        if (!m_applyingBounds) {
            if (m_hiddenOffscreen) {
                const QScopedValueRollback<bool> guard(m_applyingBounds, true);
                m_hiddenOffscreen = false;
                if (m_lastValidBounds.has_value()) {
                    detail::applyWindowPhysicalBounds(m_window.data(), *m_lastValidBounds);
                }
            }
            reapplyWindowAttributes();
        }
        return false;
    case QEvent::WinIdChange:
        reapplyWindowAttributes();
        return false;
    case QEvent::WindowDeactivate:
        scheduleBlurAutoHide();
        return false;
    case QEvent::WindowActivate:
        m_blurHideTimer.stop();
        return false;
    case QEvent::Move:
    case QEvent::Resize:
    case QEvent::WindowStateChange:
        if (!m_applyingBounds && !m_hiddenOffscreen && m_window->isVisible()) {
            captureCurrentBounds();
            m_boundsSyncTimer.start();
        }
        return false;
    default:
        return false;
    }
}

bool Win32WindowHost::shouldAutoHideOnBlur() const {
    return m_fwArgs.launched && m_fwArgs.mode == u"default";
}

bool Win32WindowHost::shouldStayOnTop() const {
    return m_fwArgs.launched && (m_fwArgs.mode == u"default" || m_fwArgs.mode == u"top");
}

void Win32WindowHost::captureCurrentBounds() {
    if (!m_window || !m_window->isVisible() || m_hiddenOffscreen ||
        detail::isWindowIconicNative(m_window.data())) {
        return;
    }
    const bool maximized = detail::isWindowMaximizedNative(m_window.data());
    m_isMaximized = maximized;
    if (maximized) {
        return;
    }
    if (const auto bounds = detail::readWindowPhysicalBounds(m_window.data());
        bounds.has_value() && isValidWindowBounds(*bounds)) {
        m_lastValidBounds = *bounds;
    }
}

void Win32WindowHost::persistAndReportBounds(bool reportToHost) {
    if (!m_lastValidBounds.has_value() || !isValidWindowBounds(*m_lastValidBounds)) {
        return;
    }
    const PersistedWindowBounds snapshot{*m_lastValidBounds, m_isMaximized};
    if (!m_lastPersisted.has_value() || *m_lastPersisted != snapshot) {
        if (savePersistedWindowBounds(m_boundsPath, snapshot)) {
            m_lastPersisted = snapshot;
        }
    }
    if (reportToHost && m_fwArgs.launched) {
        const QJsonObject boundsObj{
            {QStringLiteral("x"), snapshot.bounds.x},
            {QStringLiteral("y"), snapshot.bounds.y},
            {QStringLiteral("width"), snapshot.bounds.width},
            {QStringLiteral("height"), snapshot.bounds.height},
        };
        writeStdoutNdjson(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("fw-app-window-bounds")},
            {QStringLiteral("windowBounds"), boundsObj},
        });
    }
}

void Win32WindowHost::scheduleBlurAutoHide() {
    if (m_shuttingDown || !shouldAutoHideOnBlur() || !isWindowVisible()) {
        return;
    }
    m_blurHideTimer.start();
}

void Win32WindowHost::handleBlurTimeout() {
    if (m_shuttingDown || !shouldAutoHideOnBlur() || !isWindowVisible()) {
        return;
    }
    if (isProcessFocused()) {
        return;
    }
    hideOffscreenNoAnim(true);
}

} // namespace snow_shot::fastwindow
