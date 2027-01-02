// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_WIN32_NATIVE_OPS_H
#define SNOW_SHOT_FASTWINDOW_WIN32_NATIVE_OPS_H

#include "snow_shot/fastwindow/window_bounds.h"

#include <QVector>

#include <optional>

class QMainWindow;

namespace snow_shot::fastwindow::detail {

[[nodiscard]] std::optional<WindowBounds> readWindowPhysicalBounds(QMainWindow* window);
[[nodiscard]] bool isWindowIconicNative(QMainWindow* window);
[[nodiscard]] bool isWindowMaximizedNative(QMainWindow* window);
void applyWindowPhysicalBounds(QMainWindow* window, const WindowBounds& bounds);
void applyWindowAttributesNative(QMainWindow* window, bool skipTaskbar, bool alwaysOnTop);
void showAndFocusWindowNative(QMainWindow* window, const std::optional<WindowBounds>& bounds,
                              bool restoreMaximized, bool skipTaskbar, bool alwaysOnTop);
void hideWindowOffscreenNative(QMainWindow* window);
[[nodiscard]] QVector<MonitorRect> enumerateMonitorsNative();
[[nodiscard]] bool isCurrentProcessForegroundNative();

} // namespace snow_shot::fastwindow::detail

#endif // SNOW_SHOT_FASTWINDOW_WIN32_NATIVE_OPS_H
