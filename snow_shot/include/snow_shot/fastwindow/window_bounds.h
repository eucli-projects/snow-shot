// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_WINDOW_BOUNDS_H
#define SNOW_SHOT_FASTWINDOW_WINDOW_BOUNDS_H

#include "snow_shot/fastwindow/fw_args.h"

#include <QByteArray>
#include <QString>
#include <QVector>

#include <optional>

namespace snow_shot::fastwindow {

inline constexpr int kHiddenPositionThreshold = -9000;
inline constexpr int kMinWindowWidth = 320;
inline constexpr int kMinWindowHeight = 220;
inline constexpr int kMinVisibleOverlapWidth = 80;
inline constexpr int kMinVisibleOverlapHeight = 48;
inline constexpr int kFallbackWindowWidth = 1280;
inline constexpr int kFallbackWindowHeight = 760;

struct WindowBounds {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool operator==(const WindowBounds&) const = default;
};

struct PersistedWindowBounds {
    WindowBounds bounds;
    bool maximized = false;

    bool operator==(const PersistedWindowBounds&) const = default;
};

struct MonitorRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool operator==(const MonitorRect&) const = default;
};

struct StartupBoundsPlan {
    WindowBounds bounds;
    bool maximize = false;

    bool operator==(const StartupBoundsPlan&) const = default;
};

[[nodiscard]] bool isValidWindowBounds(const WindowBounds& bounds);
[[nodiscard]] std::optional<PersistedWindowBounds>
parsePersistedWindowBounds(const QByteArray& bytes);
[[nodiscard]] QByteArray serializePersistedWindowBounds(const PersistedWindowBounds& persisted);
[[nodiscard]] std::optional<PersistedWindowBounds> loadPersistedWindowBounds(const QString& path);
[[nodiscard]] bool savePersistedWindowBounds(const QString& path,
                                             const PersistedWindowBounds& persisted,
                                             QString* error = nullptr);
[[nodiscard]] PersistedWindowBounds
sanitizeBoundsForMonitors(const PersistedWindowBounds& input, const QVector<MonitorRect>& monitors);
[[nodiscard]] StartupBoundsPlan
resolveStartupBounds(const FwArgs& fwArgs, const std::optional<PersistedWindowBounds>& persisted,
                     const QVector<MonitorRect>& monitors,
                     const std::optional<WindowBounds>& currentBounds = std::nullopt);

} // namespace snow_shot::fastwindow

#endif // SNOW_SHOT_FASTWINDOW_WINDOW_BOUNDS_H
