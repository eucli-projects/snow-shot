// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_CONTROL_SERVER_H
#define SNOW_SHOT_FASTWINDOW_CONTROL_SERVER_H

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringView>
#include <QVector>
#include <QtTypes>

#include <functional>
#include <memory>

class QTcpServer;
class QTcpSocket;

namespace snow_shot::fastwindow {

struct AppCommandDescriptor {
    QString id;
    QString title;

    bool operator==(const AppCommandDescriptor&) const = default;
};

struct ControlServerConfig {
    QString appId;
    QString serverId;
    QString tokenPrefix;
    bool announceToStdout = false;
};

struct ControlActionRequest {
    QString action;
    QString command;
};

struct ControlActionResult {
    bool ok = false;
    QString error;
};

using ControlActionHandler = std::function<ControlActionResult(const ControlActionRequest&)>;
using ControlShutdownHandler = std::function<void()>;

[[nodiscard]] QVector<AppCommandDescriptor> availableCommands();
[[nodiscard]] QJsonArray availableCommandsJson();
[[nodiscard]] bool isKnownCommand(const QString& command);
[[nodiscard]] QString generateControlToken(QStringView prefix);

class ControlServer final : public QObject {
    Q_OBJECT

  public:
    explicit ControlServer(ControlServerConfig config, QObject* parent = nullptr);
    ~ControlServer() override;

    void setActionHandler(ControlActionHandler handler);
    void setShutdownHandler(ControlShutdownHandler handler);

    [[nodiscard]] bool start(QString* error = nullptr);
    void stop();

    [[nodiscard]] bool isRunning() const;
    [[nodiscard]] quint16 port() const;
    [[nodiscard]] QString addr() const;
    [[nodiscard]] QString url() const;
    [[nodiscard]] QString token() const;
    [[nodiscard]] const ControlServerConfig& config() const;

  private:
    struct ConnectionContext;

    void acceptConnections();
    void handleReadyRead(QTcpSocket* socket);
    void processHttpBody(QTcpSocket* socket, ConnectionContext& context, const QByteArray& body);
    void sendJsonResponse(QTcpSocket* socket, ConnectionContext& context, int statusCode,
                          const QJsonObject& payload, bool deferShutdown = false);
    void detachSocket(QTcpSocket* socket);

    ControlServerConfig m_config;
    ControlActionHandler m_actionHandler;
    ControlShutdownHandler m_shutdownHandler;
    std::unique_ptr<QTcpServer> m_server;
    QHash<QTcpSocket*, std::unique_ptr<ConnectionContext>> m_connections;
    quint16 m_port = 0;
    QString m_addr;
    QString m_url;
    QString m_token;
};

} // namespace snow_shot::fastwindow

#endif // SNOW_SHOT_FASTWINDOW_CONTROL_SERVER_H
