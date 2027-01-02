// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_LAUNCH_CONFIG_H
#define SNOW_SHOT_FASTWINDOW_LAUNCH_CONFIG_H

#include <QLatin1StringView>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QVector>

#include <functional>
#include <optional>

namespace snow_shot::fastwindow {

inline constexpr QLatin1StringView kAppId("snow-shot");
inline constexpr QLatin1StringView kBaseDesktopIdentifier("com.snowshot.app");
inline constexpr QLatin1StringView kEnvInstance("SNOW_SHOT_INSTANCE");
inline constexpr QLatin1StringView kEnvDataDir("SNOW_SHOT_DATA_DIR");
inline constexpr QLatin1StringView kLaunchConfigFileName("launch.local.json");

enum class OverrideSource {
    Cli,
    Env,
    LaunchFile,
};

[[nodiscard]] QString overrideSourceLabel(OverrideSource source);

struct OverrideEntry {
    QString key;
    QString label;
    QString value;
    OverrideSource source = OverrideSource::Cli;

    bool operator==(const OverrideEntry&) const = default;
};

struct LaunchConfig {
    QString appRoot;
    QString instance;
    std::optional<OverrideSource> instanceSource;
    QString dataDirOverride;
    std::optional<OverrideSource> dataDirSource;
    QString desktopIdentifier;
    QString defaultUserDataDir;
    QString instanceRoot;
    QString userDataDir;
    QString windowBoundsPath;
    QString singleInstancePath;
    QVector<OverrideEntry> activeOverrides;

    [[nodiscard]] bool hasOverrides() const {
        return !activeOverrides.isEmpty();
    }
};

struct LaunchConfigResult {
    bool ok = false;
    LaunchConfig config;
    QString error;
};

using EnvLookupFn = std::function<std::optional<QString>(QStringView)>;

[[nodiscard]] QString resolveDefaultAppRoot(const QString& executableDirectory);
[[nodiscard]] QString sanitizeDesktopIdentifierSegment(const QString& desktopIdentifier);
[[nodiscard]] LaunchConfigResult resolveLaunchConfig(const QString& executableDirectory,
                                                     const QStringList& arguments,
                                                     const EnvLookupFn& envLookup = {});
void writeStartupErrorAndFlush(const QString& detail);

} // namespace snow_shot::fastwindow

#endif // SNOW_SHOT_FASTWINDOW_LAUNCH_CONFIG_H
