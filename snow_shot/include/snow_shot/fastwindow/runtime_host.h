// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_RUNTIME_HOST_H
#define SNOW_SHOT_FASTWINDOW_RUNTIME_HOST_H

#include "snow_shot/fastwindow/control_server.h"
#include "snow_shot/fastwindow/fw_args.h"
#include "snow_shot/fastwindow/launch_config.h"

#include <QObject>
#include <QVector>

#include <functional>
#include <memory>

class QMainWindow;

namespace snow_shot::fastwindow {

class Win32WindowHost;

struct RuntimeHostCallbacks {
    std::function<QMainWindow*()> ensureMainWindow;
    std::function<QMainWindow*()> mainWindowIfCreated;
    std::function<void()> openSettingsPage;
    std::function<void()> hideTray;
    std::function<void()> quitApplication;
};

class FastWindowRuntimeHost final : public QObject {
    Q_OBJECT

  public:
    FastWindowRuntimeHost(FwArgs fwArgs, LaunchConfig launchConfig, QObject* parent = nullptr);
    ~FastWindowRuntimeHost() override;

    [[nodiscard]] bool startSingleInstanceServer(QString* error = nullptr);
    [[nodiscard]] bool attach(RuntimeHostCallbacks callbacks, QString* error = nullptr);
    void requestShutdown();
    void dispose();

    [[nodiscard]] const FwArgs& fwArgs() const;
    [[nodiscard]] const LaunchConfig& launchConfig() const;

  private:
    ControlActionResult handleControlRequest(const ControlActionRequest& request);
    ControlActionResult executeControlRequest(const ControlActionRequest& request);
    void executeWindowCommand(const QString& command);
    void emitAvailableCommands();

    FwArgs m_fwArgs;
    LaunchConfig m_launchConfig;
    RuntimeHostCallbacks m_callbacks;
    std::unique_ptr<ControlServer> m_singleInstanceServer;
    std::unique_ptr<ControlServer> m_fwControlServer;
    std::unique_ptr<Win32WindowHost> m_windowHost;
    QVector<ControlActionRequest> m_pendingActions;
    QString m_ownedSingleInstanceToken;
    qint64 m_ownedPid = 0;
    bool m_attached = false;
    bool m_closePending = false;
    bool m_shutdownRequested = false;
    bool m_disposed = false;
};

} // namespace snow_shot::fastwindow

#endif // SNOW_SHOT_FASTWINDOW_RUNTIME_HOST_H
