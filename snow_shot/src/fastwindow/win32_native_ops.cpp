// SPDX-License-Identifier: GPL-3.0-or-later
#include "win32_native_ops.h"

#include <QGuiApplication>
#include <QMainWindow>
#ifndef Q_OS_WIN
#include <QScreen>
#endif

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <objbase.h>
#include <shobjidl.h>
#endif

namespace snow_shot::fastwindow::detail {
namespace {

#ifdef Q_OS_WIN
constexpr int kOffscreenHideCoord = -10000;

HWND toNativeHwnd(WId windowId) {
    return reinterpret_cast<HWND>(windowId); // NOLINT(performance-no-int-to-ptr)
}

std::optional<WindowBounds> readHwndRect(HWND hwnd) {
    if (hwnd == nullptr) {
        return std::nullopt;
    }
    RECT rect{};
    if (GetWindowRect(hwnd, &rect) == 0) {
        return std::nullopt;
    }
    return WindowBounds{
        static_cast<int>(rect.left),
        static_cast<int>(rect.top),
        static_cast<int>(rect.right - rect.left),
        static_cast<int>(rect.bottom - rect.top),
    };
}

void setHwndPhysicalBounds(HWND hwnd, const WindowBounds& bounds) {
    if (hwnd == nullptr || !isValidWindowBounds(bounds)) {
        return;
    }
    constexpr UINT kFlags = SWP_NOZORDER | SWP_NOACTIVATE;
    SetWindowPos(hwnd, nullptr, bounds.x, bounds.y, bounds.width, bounds.height, kFlags);
    const auto readback = readHwndRect(hwnd);
    if (readback.has_value() && *readback != bounds) {
        SetWindowPos(hwnd, nullptr, bounds.x, bounds.y, bounds.width, bounds.height, kFlags);
    }
}

void setHwndTaskbarVisibility(HWND hwnd, bool skipTaskbar) {
    if (hwnd == nullptr) {
        return;
    }
    ITaskbarList* taskbar = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_ITaskbarList, reinterpret_cast<void**>(&taskbar));
    bool uninitCom = false;
    if (hr == CO_E_NOTINITIALIZED) {
        if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
            uninitCom = true;
            hr = CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_ITaskbarList, reinterpret_cast<void**>(&taskbar));
        }
    }
    if (SUCCEEDED(hr) && taskbar != nullptr) {
        if (SUCCEEDED(taskbar->HrInit())) {
            if (skipTaskbar) {
                taskbar->DeleteTab(hwnd);
            } else {
                taskbar->AddTab(hwnd);
            }
        }
        taskbar->Release();
    }
    if (uninitCom) {
        CoUninitialize();
    }
}

void setHwndAlwaysOnTop(HWND hwnd, bool alwaysOnTop) {
    if (hwnd == nullptr) {
        return;
    }
    HWND insertAfter = alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST;
    SetWindowPos(hwnd, insertAfter, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

struct MonitorEnumContext {
    QVector<MonitorRect> primary;
    QVector<MonitorRect> others;
};

BOOL CALLBACK collectMonitorCallback(HMONITOR monitor, HDC, LPRECT, LPARAM lParam) {
    // NOLINTNEXTLINE(performance-no-int-to-ptr)
    auto* context = reinterpret_cast<MonitorEnumContext*>(lParam);
    if (context == nullptr) {
        return FALSE;
    }
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info) != 0) {
        const MonitorRect rect{
            static_cast<int>(info.rcMonitor.left),
            static_cast<int>(info.rcMonitor.top),
            static_cast<int>(info.rcMonitor.right - info.rcMonitor.left),
            static_cast<int>(info.rcMonitor.bottom - info.rcMonitor.top),
        };
        if (rect.width > 0 && rect.height > 0) {
            if ((info.dwFlags & MONITORINFOF_PRIMARY) != 0U) {
                context->primary.push_back(rect);
            } else {
                context->others.push_back(rect);
            }
        }
    }
    return TRUE;
}
#endif

} // namespace

std::optional<WindowBounds> readWindowPhysicalBounds(QMainWindow* window) {
    if (window == nullptr) {
        return std::nullopt;
    }
#ifdef Q_OS_WIN
    const WId id = window->internalWinId();
    if (id == 0) {
        return std::nullopt;
    }
    return readHwndRect(toNativeHwnd(id));
#else
    const QRect geom = window->geometry();
    if (!geom.isValid()) {
        return std::nullopt;
    }
    return WindowBounds{geom.x(), geom.y(), geom.width(), geom.height()};
#endif
}

bool isWindowIconicNative(QMainWindow* window) {
    if (window == nullptr) {
        return false;
    }
#ifdef Q_OS_WIN
    const WId id = window->internalWinId();
    return id != 0 && IsIconic(toNativeHwnd(id)) != 0;
#else
    return window->isMinimized();
#endif
}

bool isWindowMaximizedNative(QMainWindow* window) {
    if (window == nullptr) {
        return false;
    }
#ifdef Q_OS_WIN
    const WId id = window->internalWinId();
    return id != 0 && IsZoomed(toNativeHwnd(id)) != 0;
#else
    return window->isMaximized();
#endif
}

void applyWindowPhysicalBounds(QMainWindow* window, const WindowBounds& bounds) {
    if (window == nullptr || !isValidWindowBounds(bounds)) {
        return;
    }
#ifdef Q_OS_WIN
    setHwndPhysicalBounds(toNativeHwnd(window->winId()), bounds);
#else
    window->setGeometry(bounds.x, bounds.y, bounds.width, bounds.height);
#endif
}

void applyWindowAttributesNative(QMainWindow* window, bool skipTaskbar, bool alwaysOnTop) {
#ifdef Q_OS_WIN
    if (window == nullptr || window->internalWinId() == 0) {
        return;
    }
    const HWND hwnd = toNativeHwnd(window->internalWinId());
    setHwndTaskbarVisibility(hwnd, skipTaskbar);
    setHwndAlwaysOnTop(hwnd, alwaysOnTop);
#else
    static_cast<void>(window);
    static_cast<void>(skipTaskbar);
    static_cast<void>(alwaysOnTop);
#endif
}

void showAndFocusWindowNative(QMainWindow* window, const std::optional<WindowBounds>& bounds,
                              bool restoreMaximized, bool skipTaskbar, bool alwaysOnTop) {
    if (window == nullptr) {
        return;
    }
#ifdef Q_OS_WIN
    const HWND hwnd = toNativeHwnd(window->winId());
    if (bounds.has_value() && isValidWindowBounds(*bounds)) {
        setHwndPhysicalBounds(hwnd, *bounds);
    }
    window->show();
    if (restoreMaximized) {
        ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    } else {
        if (IsIconic(hwnd) != 0) {
            ShowWindow(hwnd, SW_RESTORE);
        } else {
            ShowWindow(hwnd, SW_SHOW);
        }
        if (bounds.has_value() && isValidWindowBounds(*bounds)) {
            setHwndPhysicalBounds(hwnd, *bounds);
        }
    }
    setHwndAlwaysOnTop(hwnd, alwaysOnTop);
    setHwndTaskbarVisibility(hwnd, skipTaskbar);
    window->raise();
    window->activateWindow();
    SetForegroundWindow(hwnd);
#else
    static_cast<void>(skipTaskbar);
    static_cast<void>(alwaysOnTop);
    if (bounds.has_value() && isValidWindowBounds(*bounds)) {
        window->setGeometry(bounds->x, bounds->y, bounds->width, bounds->height);
    }
    if (restoreMaximized) {
        window->showMaximized();
    } else {
        window->show();
    }
    window->raise();
    window->activateWindow();
#endif
}

void hideWindowOffscreenNative(QMainWindow* window) {
    if (window == nullptr) {
        return;
    }
#ifdef Q_OS_WIN
    const WId id = window->internalWinId();
    if (id != 0) {
        const HWND hwnd = toNativeHwnd(id);
        if (IsZoomed(hwnd) == 0) {
            SetWindowPos(hwnd, nullptr, kOffscreenHideCoord, kOffscreenHideCoord, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        ShowWindow(hwnd, SW_HIDE);
    }
#endif
    window->hide();
}

QVector<MonitorRect> enumerateMonitorsNative() {
#ifdef Q_OS_WIN
    MonitorEnumContext context;
    EnumDisplayMonitors(nullptr, nullptr, collectMonitorCallback,
                        reinterpret_cast<LPARAM>(&context));
    QVector<MonitorRect> result = context.primary;
    result.append(context.others);
    return result;
#else
    QVector<MonitorRect> result;
    const QList<QScreen*> screens = QGuiApplication::screens();
    QScreen* primary = QGuiApplication::primaryScreen();
    if (primary != nullptr) {
        const QRect g = primary->geometry();
        result.push_back(MonitorRect{g.x(), g.y(), g.width(), g.height()});
    }
    for (QScreen* screen : screens) {
        if (screen == nullptr || screen == primary) {
            continue;
        }
        const QRect g = screen->geometry();
        result.push_back(MonitorRect{g.x(), g.y(), g.width(), g.height()});
    }
    return result;
#endif
}

bool isCurrentProcessForegroundNative() {
#ifdef Q_OS_WIN
    const HWND foreground = GetForegroundWindow();
    if (foreground == nullptr) {
        return false;
    }
    DWORD foregroundPid = 0;
    GetWindowThreadProcessId(foreground, &foregroundPid);
    return foregroundPid == GetCurrentProcessId();
#else
    return QGuiApplication::applicationState() == Qt::ApplicationActive;
#endif
}

} // namespace snow_shot::fastwindow::detail
