// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/fastwindow/launch_config.h"

#include "launch_config_parse.h"
#include "snow_shot/fastwindow/atomic_io.h"

#include <QDir>
#include <QFileInfo>

namespace snow_shot::fastwindow {
namespace {

std::optional<QString> defaultEnvLookup(QStringView name) {
    const QByteArray key = name.toUtf8();
    if (!qEnvironmentVariableIsSet(key.constData())) {
        return std::nullopt;
    }
    return qEnvironmentVariable(key.constData());
}

QString resolveSingleInstancePath(const QString& desktopIdentifier, const QString& dataDirOverride,
                                  const EnvLookupFn& lookup) {
    if (!dataDirOverride.isEmpty()) {
        return QDir(dataDirOverride).filePath(QStringLiteral("single-instance.json"));
    }
    const QString safeId = sanitizeDesktopIdentifierSegment(desktopIdentifier);
#ifdef Q_OS_WIN
    const auto localAppData = lookup(u"LOCALAPPDATA");
    if (localAppData.has_value() && !localAppData->trimmed().isEmpty()) {
        return QDir(QDir::cleanPath(QDir::fromNativeSeparators(localAppData->trimmed())))
            .filePath(QStringLiteral("FastWindow/RegisteredApps/%1/single-instance.json")
                          .arg(safeId));
    }
    const auto appData = lookup(u"APPDATA");
    if (appData.has_value() && !appData->trimmed().isEmpty()) {
        return QDir(QDir::cleanPath(QDir::fromNativeSeparators(appData->trimmed())))
            .filePath(QStringLiteral("FastWindow/RegisteredApps/%1/single-instance.json")
                          .arg(safeId));
    }
    const auto tempEnv = lookup(u"TEMP");
    const QString tempRoot = (tempEnv.has_value() && !tempEnv->trimmed().isEmpty())
                                 ? QDir::cleanPath(QDir::fromNativeSeparators(tempEnv->trimmed()))
                                 : QDir::tempPath();
    return QDir(tempRoot).filePath(
        QStringLiteral("fast-window-registered-apps/%1/single-instance.json").arg(safeId));
#else
    if (const auto xdg = lookup(u"XDG_RUNTIME_DIR"); xdg.has_value() && !xdg->trimmed().isEmpty()) {
        return QDir(QDir::cleanPath(xdg->trimmed()))
            .filePath(QStringLiteral("fast-window/registered-apps/%1/single-instance.json")
                          .arg(safeId));
    }
#ifdef Q_OS_MACOS
    if (const auto home = lookup(u"HOME"); home.has_value() && !home->trimmed().isEmpty()) {
        return QDir(QDir::cleanPath(home->trimmed()))
            .filePath(QStringLiteral("Library/Application Support/FastWindow/RegisteredApps/%1/"
                                     "single-instance.json")
                          .arg(safeId));
    }
#endif
    return QDir(QDir::tempPath())
        .filePath(
            QStringLiteral("fast-window-registered-apps/%1/single-instance.json").arg(safeId));
#endif
}

} // namespace

QString overrideSourceLabel(OverrideSource source) {
    switch (source) {
    case OverrideSource::Cli:
        return QStringLiteral("CLI 参数");
    case OverrideSource::Env:
        return QStringLiteral("环境变量");
    case OverrideSource::LaunchFile:
        return QStringLiteral("launch.local.json");
    }
    return QStringLiteral("未知来源");
}

QString resolveDefaultAppRoot(const QString& executableDirectory) {
    const QString cleanExeDir =
        QDir::cleanPath(QDir::fromNativeSeparators(executableDirectory.trimmed()));
    if (cleanExeDir.isEmpty()) {
        return cleanExeDir;
    }
    const QFileInfo exeDirInfo(cleanExeDir);
    if (exeDirInfo.fileName().compare(QStringLiteral("bin"), Qt::CaseInsensitive) == 0) {
        const QString parentDir = QDir::cleanPath(QDir(cleanExeDir).filePath(QStringLiteral("..")));
        const bool hasManifest =
            QFileInfo::exists(QDir(parentDir).filePath(QStringLiteral("fw-app.json")));
        const bool hasPortableMarker =
            QFileInfo::exists(QDir(cleanExeDir).filePath(QStringLiteral("__data_directory")));
        const bool hasShareDir =
            QFileInfo::exists(QDir(parentDir).filePath(QStringLiteral("share/snow-shot")));
        if (hasManifest || hasPortableMarker || hasShareDir) {
            return parentDir;
        }
    }
    return cleanExeDir;
}

QString sanitizeDesktopIdentifierSegment(const QString& desktopIdentifier) {
    QString safe;
    safe.reserve(desktopIdentifier.size());
    for (const QChar ch : desktopIdentifier) {
        safe.push_back(detail::isValidInstanceChar(ch) ? ch : u'_');
    }
    return safe;
}

LaunchConfigResult resolveLaunchConfig(const QString& executableDirectory,
                                       const QStringList& arguments,
                                       const EnvLookupFn& envLookup) {
    LaunchConfigResult result;
    const QString appRoot = resolveDefaultAppRoot(executableDirectory);
    if (appRoot.isEmpty()) {
        result.error = QStringLiteral("无法解析程序根目录");
        return result;
    }

    const EnvLookupFn effectiveLookup = envLookup ? envLookup : EnvLookupFn(defaultEnvLookup);

    detail::ParsedOverrides fileOverrides;
    if (!detail::loadLaunchLocalFile(appRoot, &fileOverrides, &result.error)) {
        return result;
    }
    detail::ParsedOverrides envOverrides;
    if (!detail::parseEnvOverrides(effectiveLookup, &envOverrides, &result.error)) {
        return result;
    }
    detail::ParsedOverrides cliOverrides;
    if (!detail::parseCliOverrides(arguments, &cliOverrides, &result.error)) {
        return result;
    }

    LaunchConfig config;
    config.appRoot = appRoot;
    if (cliOverrides.instance.has_value()) {
        config.instance = *cliOverrides.instance;
        config.instanceSource = OverrideSource::Cli;
    } else if (envOverrides.instance.has_value()) {
        config.instance = *envOverrides.instance;
        config.instanceSource = OverrideSource::Env;
    } else if (fileOverrides.instance.has_value()) {
        config.instance = *fileOverrides.instance;
        config.instanceSource = OverrideSource::LaunchFile;
    }

    if (cliOverrides.dataDir.has_value()) {
        config.dataDirOverride = *cliOverrides.dataDir;
        config.dataDirSource = OverrideSource::Cli;
    } else if (envOverrides.dataDir.has_value()) {
        config.dataDirOverride = *envOverrides.dataDir;
        config.dataDirSource = OverrideSource::Env;
    } else if (fileOverrides.dataDir.has_value()) {
        config.dataDirOverride = *fileOverrides.dataDir;
        config.dataDirSource = OverrideSource::LaunchFile;
    }

    if (config.instanceSource.has_value()) {
        config.activeOverrides.push_back(OverrideEntry{
            QStringLiteral("instance"),
            QStringLiteral("实例标识"),
            config.instance,
            *config.instanceSource,
        });
    }
    if (config.dataDirSource.has_value()) {
        config.activeOverrides.push_back(OverrideEntry{
            QStringLiteral("dataDir"),
            QStringLiteral("自定义数据目录"),
            QDir::toNativeSeparators(config.dataDirOverride),
            *config.dataDirSource,
        });
    }

    config.desktopIdentifier =
        config.instance.isEmpty()
            ? QString::fromLatin1(kBaseDesktopIdentifier)
            : QString::fromLatin1(kBaseDesktopIdentifier) + u'.' + config.instance;
    config.defaultUserDataDir = QDir(config.appRoot).filePath(QStringLiteral("user-data"));
    config.instanceRoot =
        config.dataDirOverride.isEmpty() ? config.appRoot : config.dataDirOverride;
    config.userDataDir = QDir(config.instanceRoot).filePath(QStringLiteral("user-data"));
    config.windowBoundsPath =
        QDir(config.instanceRoot).filePath(QStringLiteral("window-bounds.json"));
    config.singleInstancePath = resolveSingleInstancePath(
        config.desktopIdentifier, config.dataDirOverride, effectiveLookup);

    result.ok = true;
    result.config = std::move(config);
    return result;
}

void writeStartupErrorAndFlush(const QString& detail) {
    const QString message =
        QStringLiteral("[snow-shot] 启动配置非法，拒绝启动: %1\n").arg(detail);
    static_cast<void>(writeStderrUtf8(message));
}

} // namespace snow_shot::fastwindow
