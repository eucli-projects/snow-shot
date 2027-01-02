// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/fastwindow/runtime_host.h"

#include "snow_shot/fastwindow/atomic_io.h"
#include "snow_shot/fastwindow/override_badge.h"
#include "snow_shot/fastwindow/single_instance_state.h"
#include "snow_shot/fastwindow/win32_window_host.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonObject>
#include <QMainWindow>

#include <utility>

namespace snow_shot::fastwindow {

FastWindowRuntimeHost::FastWindowRuntimeHost(FwArgs fwArgs, LaunchConfig launchConfig,
                                             QObject* parent)
    : QObject(parent), m_fwArgs(std::move(fwArgs)), m_launchConfig(std::move(launchConfig)) {}

FastWindowRuntimeHost::~FastWindowRuntimeHost() {
    dispose();
}

bool FastWindowRuntimeHost::startSingleInstanceServer(QString* error) {
    if (m_singleInstanceServer && m_singleInstanceServer->isRunning()) {
        return true;
    }

    ControlServerConfig config;
    config.appId = QString::fromLatin1(kAppId);
    config.serverId = QString::fromLatin1(kSingleInstanceServerId);
    config.tokenPrefix = QStringLiteral("snow-shot-single");
    config.announceToStdout = false;

    m_singleInstanceServer = std::make_unique<ControlServer>(std::move(config), this);
    m_singleInstanceServer->setActionHandler(
        [this](const ControlActionRequest& request) { return handleControlRequest(request); });
    m_singleInstanceServer->setShutdownHandler([this]() { requestShutdown(); });

    if (!m_singleInstanceServer->start(error)) {
        m_singleInstanceServer.reset();
        return false;
    }

    m_ownedSingleInstanceToken = m_singleInstanceServer->token();
    m_ownedPid = QCoreApplication::applicationPid();

    SingleInstanceRecord record;
    record.appId = QString::fromLatin1(kAppId);
    record.desktopIdentifier = m_launchConfig.desktopIdentifier;
    record.serverId = QString::fromLatin1(kSingleInstanceServerId);
    record.addr = m_singleInstanceServer->addr();
    record.token = m_ownedSingleInstanceToken;
    record.pid = m_ownedPid;
    record.updatedAt = QDateTime::currentMSecsSinceEpoch();

    if (!writeSingleInstanceStateFile(m_launchConfig.singleInstancePath, record, error)) {
        m_singleInstanceServer->stop();
        m_singleInstanceServer.reset();
        return false;
    }
    return true;
}

bool FastWindowRuntimeHost::attach(RuntimeHostCallbacks callbacks, QString* error) {
    m_callbacks = std::move(callbacks);
    QMainWindow* mainWindow =
        m_callbacks.ensureMainWindow ? m_callbacks.ensureMainWindow() : nullptr;
    if (mainWindow == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral("无法初始化 Snow Shot 主窗口");
        }
        return false;
    }

    m_windowHost = std::make_unique<Win32WindowHost>(
        m_fwArgs, m_launchConfig.windowBoundsPath, [this]() { requestShutdown(); }, this);
    m_windowHost->attach(mainWindow);
    static_cast<void>(OverrideBadgeController::attachIfNeeded(mainWindow, m_launchConfig));

    ControlServerConfig controlConfig;
    controlConfig.appId = QString::fromLatin1(kAppId);
    controlConfig.serverId = QString::fromLatin1(kFwControlServerId);
    controlConfig.tokenPrefix = QStringLiteral("snow-shot-control");
    controlConfig.announceToStdout = true;

    m_fwControlServer = std::make_unique<ControlServer>(std::move(controlConfig), this);
    m_fwControlServer->setActionHandler(
        [this](const ControlActionRequest& request) { return handleControlRequest(request); });
    m_fwControlServer->setShutdownHandler([this]() { requestShutdown(); });

    // Order contract: fw-app-control-ready MUST be emitted strictly before fw-app-commands.
    if (!m_fwControlServer->start(error)) {
        m_fwControlServer.reset();
        return false;
    }
    emitAvailableCommands();

    m_attached = true;

    if (m_closePending) {
        requestShutdown();
        return true;
    }

    if (m_fwArgs.action == u"hide") {
        m_windowHost->hideOffscreenNoAnim(false);
    } else {
        m_windowHost->showAndFocus();
        if (!m_fwArgs.command.isEmpty() && isKnownCommand(m_fwArgs.command)) {
            executeWindowCommand(m_fwArgs.command);
        }
    }

    const QVector<ControlActionRequest> queued = std::exchange(m_pendingActions, {});
    for (const ControlActionRequest& request : queued) {
        if (m_shutdownRequested) {
            break;
        }
        static_cast<void>(executeControlRequest(request));
    }
    return true;
}

void FastWindowRuntimeHost::requestShutdown() {
    if (m_shutdownRequested) {
        return;
    }
    if (!m_attached) {
        m_closePending = true;
    }
    m_shutdownRequested = true;
    if (m_windowHost) {
        m_windowHost->markShuttingDown();
        m_windowHost->flushBounds(m_fwArgs.launched);
    }
    dispose();
    if (m_callbacks.quitApplication) {
        m_callbacks.quitApplication();
    } else if (QCoreApplication::instance() != nullptr) {
        QCoreApplication::quit();
    }
}

void FastWindowRuntimeHost::dispose() {
    if (m_disposed) {
        return;
    }
    m_disposed = true;

    try {
        if (m_windowHost) {
            m_windowHost->markShuttingDown();
            m_windowHost->flushBounds(m_fwArgs.launched);
        }
    } catch (...) {
    }

    try {
        if (m_callbacks.hideTray) {
            m_callbacks.hideTray();
        }
    } catch (...) {
    }

    try {
        if (!m_ownedSingleInstanceToken.isEmpty() && m_ownedPid > 0) {
            removeSingleInstanceStateIfOwned(m_launchConfig.singleInstancePath,
                                             m_launchConfig.desktopIdentifier,
                                             m_ownedSingleInstanceToken, m_ownedPid);
        }
    } catch (...) {
    }

    try {
        if (m_fwControlServer) {
            m_fwControlServer->stop();
        }
    } catch (...) {
    }

    try {
        if (m_singleInstanceServer) {
            m_singleInstanceServer->stop();
        }
    } catch (...) {
    }
}

const FwArgs& FastWindowRuntimeHost::fwArgs() const {
    return m_fwArgs;
}

const LaunchConfig& FastWindowRuntimeHost::launchConfig() const {
    return m_launchConfig;
}

ControlActionResult
FastWindowRuntimeHost::handleControlRequest(const ControlActionRequest& request) {
    if (m_shutdownRequested) {
        return {true, {}};
    }
    if (!m_attached) {
        m_pendingActions.push_back(request);
        return {true, {}};
    }
    return executeControlRequest(request);
}

ControlActionResult
FastWindowRuntimeHost::executeControlRequest(const ControlActionRequest& request) {
    if (!m_windowHost) {
        return {false, QStringLiteral("主窗口宿主尚未初始化")};
    }
    if (request.action == u"show") {
        m_windowHost->showAndFocus();
        executeWindowCommand(request.command);
        return {true, {}};
    }
    if (request.action == u"hide") {
        m_windowHost->hideOffscreenNoAnim(m_fwArgs.launched);
        return {true, {}};
    }
    if (request.action == u"toggle") {
        if (m_windowHost->isWindowVisible()) {
            m_windowHost->hideOffscreenNoAnim(m_fwArgs.launched);
        } else {
            m_windowHost->showAndFocus();
            executeWindowCommand(request.command);
        }
        return {true, {}};
    }
    return {false, QStringLiteral("未知窗口指令: ") + request.action};
}

void FastWindowRuntimeHost::executeWindowCommand(const QString& command) {
    if (command.isEmpty() || command == u"open-main") {
        return;
    }
    if (command == u"open-settings" && m_callbacks.openSettingsPage) {
        m_callbacks.openSettingsPage();
        if (m_windowHost) {
            m_windowHost->reapplyWindowAttributes();
        }
    }
}

void FastWindowRuntimeHost::emitAvailableCommands() {
    writeStdoutNdjson(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("fw-app-commands")},
        {QStringLiteral("commands"), availableCommandsJson()},
    });
}

} // namespace snow_shot::fastwindow
