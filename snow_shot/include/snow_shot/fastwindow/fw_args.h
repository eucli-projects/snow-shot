// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_FW_ARGS_H
#define SNOW_SHOT_FASTWINDOW_FW_ARGS_H

#include <QString>
#include <QStringList>

#include <optional>

namespace snow_shot::fastwindow {

struct FwArgs {
    bool launched = false;
    QString action = QStringLiteral("toggle");
    QString mode = QStringLiteral("default");
    QString command;
    std::optional<int> x;
    std::optional<int> y;
    std::optional<int> width;
    std::optional<int> height;

    bool operator==(const FwArgs&) const = default;
};

[[nodiscard]] FwArgs parseFwArgs(const QStringList& arguments);
[[nodiscard]] QStringList stripFastWindowArgs(const QStringList& arguments);

} // namespace snow_shot::fastwindow

#endif // SNOW_SHOT_FASTWINDOW_FW_ARGS_H
