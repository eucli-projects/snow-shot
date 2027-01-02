// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_LAUNCH_CONFIG_PARSE_H
#define SNOW_SHOT_FASTWINDOW_LAUNCH_CONFIG_PARSE_H

#include "snow_shot/fastwindow/launch_config.h"

#include <QString>
#include <QStringList>

#include <optional>

namespace snow_shot::fastwindow::detail {

struct ParsedOverrides {
    std::optional<QString> instance;
    std::optional<QString> dataDir;
};

[[nodiscard]] bool isValidInstanceChar(QChar ch);
[[nodiscard]] bool loadLaunchLocalFile(const QString& appRoot, ParsedOverrides* out,
                                       QString* errorOut);
[[nodiscard]] bool parseEnvOverrides(const EnvLookupFn& lookup, ParsedOverrides* out,
                                     QString* errorOut);
[[nodiscard]] bool parseCliOverrides(const QStringList& arguments, ParsedOverrides* out,
                                     QString* errorOut);

} // namespace snow_shot::fastwindow::detail

#endif // SNOW_SHOT_FASTWINDOW_LAUNCH_CONFIG_PARSE_H
