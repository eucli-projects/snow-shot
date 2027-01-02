// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/fastwindow/pre_qt_bootstrap.h"

#include "snow_shot/fastwindow/single_instance_state.h"
#include "snow_shot/storage/internalpaths.h"

#include <QDir>
#include <QFileInfo>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shellapi.h>
#endif

namespace snow_shot::fastwindow {
namespace {

QStringList collectNativeArguments(int argc, char* argv[]) {
#ifdef Q_OS_WIN
    int wideArgc = 0;
    LPWSTR* wideArgv = CommandLineToArgvW(GetCommandLineW(), &wideArgc);
    if (wideArgv != nullptr) {
        QStringList args;
        args.reserve(wideArgc);
        for (int i = 0; i < wideArgc; ++i) {
            args.push_back(QString::fromWCharArray(wideArgv[i]));
        }
        LocalFree(wideArgv);
        return args;
    }
#endif
    QStringList args;
    args.reserve(argc);
    for (int i = 0; i < argc; ++i) {
        args.push_back(QString::fromLocal8Bit(argv[i]));
    }
    return args;
}

QString resolveCurrentExecutableDirectory(const QStringList& arguments) {
#ifdef Q_OS_WIN
    wchar_t pathBuffer[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, pathBuffer, 32768);
    if (length > 0 && length < 32768) {
        return QFileInfo(QString::fromWCharArray(pathBuffer, static_cast<int>(length)))
            .absolutePath();
    }
#endif
    if (!arguments.isEmpty()) {
        return QFileInfo(arguments.first()).absolutePath();
    }
    return QDir::currentPath();
}

void setIsolatedProcessTempEnv(const QString& tempDir) {
    const QString nativeTemp = QDir::toNativeSeparators(tempDir);
    const QByteArray utf8Temp = nativeTemp.toUtf8();
    qputenv("TEMP", utf8Temp);
    qputenv("TMP", utf8Temp);
#ifdef Q_OS_WIN
    const std::wstring wideTemp = nativeTemp.toStdWString();
    SetEnvironmentVariableW(L"TEMP", wideTemp.c_str());
    SetEnvironmentVariableW(L"TMP", wideTemp.c_str());
#endif
}

} // namespace

PreQtBootstrapResult bootstrapPreQt(int argc, char* argv[]) {
    PreQtBootstrapResult result;
    const QStringList fullArguments = collectNativeArguments(argc, argv);
    const QStringList operands = fullArguments.mid(1);
    const QString exeDir = resolveCurrentExecutableDirectory(fullArguments);

    result.fwArgs = parseFwArgs(operands);

    const LaunchConfigResult configResult = resolveLaunchConfig(exeDir, operands);
    if (!configResult.ok) {
        writeStartupErrorAndFlush(configResult.error);
        result.action = BootstrapAction::ExitConfigError;
        result.exitCode = 2;
        return result;
    }
    result.launchConfig = configResult.config;

    const ForwardOutcome forwardOutcome = tryForwardExistingInstance(
        result.launchConfig.singleInstancePath, result.launchConfig.desktopIdentifier,
        result.fwArgs);
    if (forwardOutcome == ForwardOutcome::Forwarded ||
        forwardOutcome == ForwardOutcome::RejectedByPrimary) {
        result.action = BootstrapAction::ExitClean;
        result.exitCode = 0;
        return result;
    }

    if (result.fwArgs.action == u"close") {
        result.action = BootstrapAction::ExitClean;
        result.exitCode = 0;
        return result;
    }

    const auto writableIssue = storage::ensureWritableDirectory(result.launchConfig.userDataDir);
    if (writableIssue != storage::StorageDirectoryIssue::None) {
        writeStartupErrorAndFlush(QStringLiteral("用户数据目录不可创建或不可写: ") +
                                  result.launchConfig.userDataDir);
        result.action = BootstrapAction::ExitConfigError;
        result.exitCode = 2;
        return result;
    }

    const QString isolatedTempDir =
        QDir(result.launchConfig.userDataDir)
            .filePath(QStringLiteral(".snow-shot-device-state/temp"));
    if (!QDir().mkpath(isolatedTempDir)) {
        writeStartupErrorAndFlush(QStringLiteral("隔离临时目录创建失败: ") + isolatedTempDir);
        result.action = BootstrapAction::ExitConfigError;
        result.exitCode = 2;
        return result;
    }
    setIsolatedProcessTempEnv(isolatedTempDir);

    storage::PathInputs pathInputs;
    pathInputs.executableDirectory = exeDir;
    pathInputs.explicitPortableDirectory = result.launchConfig.userDataDir;
    pathInputs.strictIsolated = true;
    storage::initializeStorageLayout(pathInputs);

    if (!storage::storageLayout().portable() ||
        storage::storageLayout().defaultDirectory.isEmpty()) {
        writeStartupErrorAndFlush(QStringLiteral("严格隔离存储布局初始化失败: ") +
                                  result.launchConfig.userDataDir);
        result.action = BootstrapAction::ExitConfigError;
        result.exitCode = 2;
        return result;
    }

    result.action = BootstrapAction::Continue;
    result.exitCode = 0;
    return result;
}

} // namespace snow_shot::fastwindow
