// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/fastwindow/window_bounds.h"

#include "snow_shot/fastwindow/atomic_io.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <algorithm>
#include <cmath>
#include <limits>

namespace snow_shot::fastwindow {
namespace {

bool extractIntField(const QJsonObject& obj, QLatin1StringView key, int* valueOut) {
    const QJsonValue val = obj.value(key);
    if (!val.isDouble()) {
        return false;
    }
    const double number = val.toDouble();
    if (!std::isfinite(number) || std::floor(number) != number) {
        return false;
    }
    if (number < static_cast<double>(std::numeric_limits<int>::min()) ||
        number > static_cast<double>(std::numeric_limits<int>::max())) {
        return false;
    }
    *valueOut = static_cast<int>(number);
    return true;
}

std::optional<MonitorRect> bestOverlappingMonitor(const WindowBounds& bounds,
                                                  const QVector<MonitorRect>& monitors) {
    const qint64 winLeft = bounds.x;
    const qint64 winTop = bounds.y;
    const qint64 winRight = winLeft + bounds.width;
    const qint64 winBottom = winTop + bounds.height;

    std::optional<MonitorRect> best;
    qint64 bestArea = -1;
    for (const MonitorRect& monitor : monitors) {
        if (monitor.width <= 0 || monitor.height <= 0) {
            continue;
        }
        const qint64 monLeft = monitor.x;
        const qint64 monTop = monitor.y;
        const qint64 monRight = monLeft + monitor.width;
        const qint64 monBottom = monTop + monitor.height;

        const qint64 overlapW = std::min(winRight, monRight) - std::max(winLeft, monLeft);
        const qint64 overlapH = std::min(winBottom, monBottom) - std::max(winTop, monTop);
        if (overlapW >= kMinVisibleOverlapWidth && overlapH >= kMinVisibleOverlapHeight) {
            const qint64 area = overlapW * overlapH;
            if (area > bestArea) {
                bestArea = area;
                best = monitor;
            }
        }
    }
    return best;
}

WindowBounds centeredBoundsOnPrimary(int desiredWidth, int desiredHeight,
                                     const QVector<MonitorRect>& monitors) {
    int width = std::max(desiredWidth, kMinWindowWidth);
    int height = std::max(desiredHeight, kMinWindowHeight);
    if (monitors.isEmpty() || monitors.first().width <= 0 || monitors.first().height <= 0) {
        return WindowBounds{0, 0, width, height};
    }
    const MonitorRect& primary = monitors.first();
    width = std::min(width, std::max(primary.width, kMinWindowWidth));
    height = std::min(height, std::max(primary.height, kMinWindowHeight));
    const int offsetX = std::max(0, primary.width - width) / 2;
    const int offsetY = std::max(0, primary.height - height) / 2;
    return WindowBounds{primary.x + offsetX, primary.y + offsetY, width, height};
}

} // namespace

bool isValidWindowBounds(const WindowBounds& bounds) {
    return bounds.x > kHiddenPositionThreshold && bounds.y > kHiddenPositionThreshold &&
           bounds.width >= kMinWindowWidth && bounds.height >= kMinWindowHeight;
}

std::optional<PersistedWindowBounds> parsePersistedWindowBounds(const QByteArray& bytes) {
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        return std::nullopt;
    }
    const QJsonObject obj = doc.object();
    PersistedWindowBounds parsed;
    if (!extractIntField(obj, QLatin1StringView("x"), &parsed.bounds.x) ||
        !extractIntField(obj, QLatin1StringView("y"), &parsed.bounds.y) ||
        !extractIntField(obj, QLatin1StringView("width"), &parsed.bounds.width) ||
        !extractIntField(obj, QLatin1StringView("height"), &parsed.bounds.height)) {
        return std::nullopt;
    }
    if (!isValidWindowBounds(parsed.bounds)) {
        return std::nullopt;
    }
    const QJsonValue maximizedVal = obj.value(QStringLiteral("maximized"));
    if (maximizedVal.isBool()) {
        parsed.maximized = maximizedVal.toBool();
    }
    return parsed;
}

QByteArray serializePersistedWindowBounds(const PersistedWindowBounds& persisted) {
    const QJsonObject obj{
        {QStringLiteral("x"), persisted.bounds.x},
        {QStringLiteral("y"), persisted.bounds.y},
        {QStringLiteral("width"), persisted.bounds.width},
        {QStringLiteral("height"), persisted.bounds.height},
        {QStringLiteral("maximized"), persisted.maximized},
    };
    return QJsonDocument(obj).toJson(QJsonDocument::Indented);
}

std::optional<PersistedWindowBounds> loadPersistedWindowBounds(const QString& path) {
    if (path.trimmed().isEmpty()) {
        return std::nullopt;
    }
    QFile file(path);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    return parsePersistedWindowBounds(file.readAll());
}

bool savePersistedWindowBounds(const QString& path, const PersistedWindowBounds& persisted,
                               QString* error) {
    if (!isValidWindowBounds(persisted.bounds)) {
        if (error != nullptr) {
            *error = QStringLiteral("拒绝持久化非法窗口边界");
        }
        return false;
    }
    return writeFileAtomic(path, serializePersistedWindowBounds(persisted), error);
}

PersistedWindowBounds sanitizeBoundsForMonitors(const PersistedWindowBounds& input,
                                                const QVector<MonitorRect>& monitors) {
    int width = std::max(input.bounds.width, kMinWindowWidth);
    int height = std::max(input.bounds.height, kMinWindowHeight);
    if (monitors.isEmpty()) {
        return PersistedWindowBounds{WindowBounds{input.bounds.x, input.bounds.y, width, height},
                                     input.maximized};
    }

    const WindowBounds candidate{input.bounds.x, input.bounds.y, width, height};
    if (const auto target = bestOverlappingMonitor(candidate, monitors)) {
        width = std::min(width, std::max(target->width, kMinWindowWidth));
        height = std::min(height, std::max(target->height, kMinWindowHeight));
        const int maxY = target->y + std::max(0, target->height - kMinVisibleOverlapHeight);
        const int clampedY = std::clamp(input.bounds.y, target->y, std::max(target->y, maxY));
        return PersistedWindowBounds{WindowBounds{input.bounds.x, clampedY, width, height},
                                     input.maximized};
    }

    return PersistedWindowBounds{centeredBoundsOnPrimary(width, height, monitors), input.maximized};
}

StartupBoundsPlan resolveStartupBounds(const FwArgs& fwArgs,
                                       const std::optional<PersistedWindowBounds>& persisted,
                                       const QVector<MonitorRect>& monitors,
                                       const std::optional<WindowBounds>& currentBounds) {
    const bool hasExtPos = fwArgs.x.has_value() && fwArgs.y.has_value();
    const bool hasExtSize = fwArgs.width.has_value() && fwArgs.height.has_value();

    if (hasExtPos && hasExtSize) {
        return StartupBoundsPlan{
            WindowBounds{*fwArgs.x, *fwArgs.y, std::max(*fwArgs.width, kMinWindowWidth),
                         std::max(*fwArgs.height, kMinWindowHeight)},
            false,
        };
    }

    std::optional<PersistedWindowBounds> sanitizedPersisted;
    if (persisted.has_value() && isValidWindowBounds(persisted->bounds)) {
        sanitizedPersisted = sanitizeBoundsForMonitors(*persisted, monitors);
    }

    const int defaultWidth = (currentBounds.has_value() && isValidWindowBounds(*currentBounds))
                                 ? currentBounds->width
                                 : kFallbackWindowWidth;
    const int defaultHeight = (currentBounds.has_value() && isValidWindowBounds(*currentBounds))
                                  ? currentBounds->height
                                  : kFallbackWindowHeight;
    const WindowBounds fallback = centeredBoundsOnPrimary(defaultWidth, defaultHeight, monitors);

    if (hasExtPos) {
        const WindowBounds& baseSize =
            sanitizedPersisted.has_value() ? sanitizedPersisted->bounds : fallback;
        return StartupBoundsPlan{
            WindowBounds{*fwArgs.x, *fwArgs.y, baseSize.width, baseSize.height},
            false,
        };
    }

    if (hasExtSize) {
        const int width = std::max(*fwArgs.width, kMinWindowWidth);
        const int height = std::max(*fwArgs.height, kMinWindowHeight);
        if (sanitizedPersisted.has_value()) {
            return StartupBoundsPlan{
                WindowBounds{sanitizedPersisted->bounds.x, sanitizedPersisted->bounds.y, width,
                             height},
                false,
            };
        }
        return StartupBoundsPlan{centeredBoundsOnPrimary(width, height, monitors), false};
    }

    if (sanitizedPersisted.has_value()) {
        return StartupBoundsPlan{sanitizedPersisted->bounds, sanitizedPersisted->maximized};
    }

    return StartupBoundsPlan{fallback, false};
}

} // namespace snow_shot::fastwindow
