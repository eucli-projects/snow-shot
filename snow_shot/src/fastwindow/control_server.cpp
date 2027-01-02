// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/fastwindow/control_server.h"

#include "control_http.h"
#include "snow_shot/fastwindow/atomic_io.h"
#include "snow_shot/fastwindow/single_instance_state.h"

#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <utility>

namespace snow_shot::fastwindow {
namespace {

constexpr int kConnectionReadTimeoutMs = 2000;
constexpr int kShutdownFlushFallbackMs = 20;

} // namespace

struct ControlServer::ConnectionContext {
    QByteArray buffer;
    std::unique_ptr<QTimer> readTimer;
    std::function<void()> onDisconnected;
    bool responded = false;
};

ControlServer::ControlServer(ControlServerConfig config, QObject* parent)
    : QObject(parent), m_config(std::move(config)) {}

ControlServer::~ControlServer() {
    stop();
}

void ControlServer::setActionHandler(ControlActionHandler handler) {
    m_actionHandler = std::move(handler);
}

void ControlServer::setShutdownHandler(ControlShutdownHandler handler) {
    m_shutdownHandler = std::move(handler);
}

bool ControlServer::start(QString* error) {
    if (isRunning()) {
        return true;
    }
    m_token = generateControlToken(m_config.tokenPrefix);
    m_server = std::make_unique<QTcpServer>(this);
    connect(m_server.get(), &QTcpServer::newConnection, this, &ControlServer::acceptConnections);
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        if (error != nullptr) {
            *error = QStringLiteral("启动控制服务 %1 失败: %2")
                         .arg(m_config.serverId, m_server->errorString());
        }
        m_server.reset();
        return false;
    }

    m_port = m_server->serverPort();
    m_addr = QStringLiteral("127.0.0.1:%1").arg(m_port);
    m_url = QStringLiteral("http://") + m_addr;

    if (m_config.announceToStdout) {
        const QJsonObject control{
            {QStringLiteral("mode"), QStringLiteral("http")},
            {QStringLiteral("url"), m_url},
            {QStringLiteral("token"), m_token},
            {QStringLiteral("appId"), m_config.appId},
            {QStringLiteral("serverId"), m_config.serverId},
            {QStringLiteral("protocolVersion"), kControlProtocolVersion},
        };
        writeStdoutNdjson(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("fw-app-control-ready")},
            {QStringLiteral("control"), control},
        });
    }
    return true;
}

void ControlServer::stop() {
    if (m_server) {
        m_server->close();
        while (m_server->hasPendingConnections()) {
            if (QTcpSocket* pending = m_server->nextPendingConnection()) {
                pending->abort();
                pending->deleteLater();
            }
        }
        m_server.reset();
    }
    auto active = std::exchange(m_connections, {});
    for (auto it = active.begin(); it != active.end(); ++it) {
        QTcpSocket* socket = it.key();
        if (it.value() && it.value()->readTimer) {
            it.value()->readTimer->stop();
        }
        if (socket != nullptr) {
            QObject::disconnect(socket, nullptr, this, nullptr);
            socket->abort();
            socket->deleteLater();
        }
    }
    m_port = 0;
}

bool ControlServer::isRunning() const {
    return m_server && m_server->isListening();
}

quint16 ControlServer::port() const {
    return m_port;
}

QString ControlServer::addr() const {
    return m_addr;
}

QString ControlServer::url() const {
    return m_url;
}

QString ControlServer::token() const {
    return m_token;
}

const ControlServerConfig& ControlServer::config() const {
    return m_config;
}

void ControlServer::acceptConnections() {
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket* socket = m_server->nextPendingConnection();
        if (socket == nullptr) {
            continue;
        }
        auto context = std::make_unique<ConnectionContext>();
        context->readTimer = std::make_unique<QTimer>();
        context->readTimer->setSingleShot(true);
        QPointer<QTcpSocket> guardedSocket(socket);
        connect(context->readTimer.get(), &QTimer::timeout, this, [this, guardedSocket]() {
            if (!guardedSocket) {
                return;
            }
            const auto it = m_connections.find(guardedSocket.data());
            if (it == m_connections.end() || !it.value() || it.value()->responded) {
                return;
            }
            sendJsonResponse(
                guardedSocket.data(), *it.value(), 408,
                QJsonObject{{QStringLiteral("ok"), false},
                            {QStringLiteral("error"), QStringLiteral("读取控制请求超时")}});
        });
        context->readTimer->start(kConnectionReadTimeoutMs);
        m_connections.insert(socket, std::move(context));

        connect(socket, &QTcpSocket::readyRead, this,
                [this, socket]() { handleReadyRead(socket); });
        connect(socket, &QTcpSocket::disconnected, this,
                [this, socket]() { detachSocket(socket); });
        handleReadyRead(socket);
    }
}

void ControlServer::handleReadyRead(QTcpSocket* socket) {
    const auto it = m_connections.find(socket);
    if (it == m_connections.end() || !it.value() || it.value()->responded) {
        return;
    }
    ConnectionContext& context = *it.value();
    context.buffer.append(socket->readAll());

    const detail::ParsedControlHttp parsed =
        detail::parseControlHttpBuffer(context.buffer, m_token);
    if (parsed.status == detail::HttpParseStatus::Incomplete) {
        return;
    }
    if (parsed.status == detail::HttpParseStatus::ImmediateError) {
        sendJsonResponse(socket, context, parsed.errorStatusCode, parsed.errorPayload);
        return;
    }
    processHttpBody(socket, context, parsed.body);
}

void ControlServer::processHttpBody(QTcpSocket* socket, ConnectionContext& context,
                                    const QByteArray& body) {
    QJsonObject requestObj;
    const QByteArray trimmedBody = body.trimmed();
    if (!trimmedBody.isEmpty()) {
        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(trimmedBody, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            sendJsonResponse(socket, context, 400,
                             detail::makePeerIdentityPayload(
                                 m_config, false, QStringLiteral("控制请求体不是合法 JSON 对象")));
            return;
        }
        requestObj = doc.object();
    }

    QString action = QStringLiteral("show");
    if (requestObj.contains(QStringLiteral("action")) &&
        !requestObj.value(QStringLiteral("action")).isNull()) {
        const QJsonValue actionVal = requestObj.value(QStringLiteral("action"));
        if (!actionVal.isString()) {
            sendJsonResponse(socket, context, 400,
                             detail::makePeerIdentityPayload(
                                 m_config, false, QStringLiteral("字段 action 必须是字符串")));
            return;
        }
        action = actionVal.toString().trimmed();
    }

    QString command;
    if (requestObj.contains(QStringLiteral("command")) &&
        !requestObj.value(QStringLiteral("command")).isNull()) {
        const QJsonValue commandVal = requestObj.value(QStringLiteral("command"));
        if (!commandVal.isString()) {
            sendJsonResponse(socket, context, 400,
                             detail::makePeerIdentityPayload(
                                 m_config, false, QStringLiteral("字段 command 必须是字符串")));
            return;
        }
        command = commandVal.toString().trimmed();
    }

    if (action == u"describeCapabilities") {
        QJsonObject payload = detail::makePeerIdentityPayload(m_config, true);
        payload.insert(QStringLiteral("capabilities"), QJsonArray{});
        sendJsonResponse(socket, context, 200, payload);
        return;
    }

    if (action == u"describeHostShortcuts") {
        QJsonObject payload = detail::makePeerIdentityPayload(m_config, true);
        payload.insert(QStringLiteral("hostShortcuts"), availableCommandsJson());
        sendJsonResponse(socket, context, 200, payload);
        return;
    }

    const bool knownAction =
        action == u"show" || action == u"hide" || action == u"toggle" || action == u"close";
    if (!knownAction) {
        sendJsonResponse(
            socket, context, 400,
            detail::makePeerIdentityPayload(m_config, false, QStringLiteral("未知窗口指令: ") + action));
        return;
    }

    if (!command.isEmpty() && !isKnownCommand(command)) {
        sendJsonResponse(
            socket, context, 400,
            detail::makePeerIdentityPayload(m_config, false, QStringLiteral("未知命令: ") + command));
        return;
    }

    if (action == u"close") {
        sendJsonResponse(socket, context, 200, detail::makePeerIdentityPayload(m_config, true),
                         true);
        return;
    }

    if (!m_actionHandler) {
        sendJsonResponse(socket, context, 200, detail::makePeerIdentityPayload(m_config, true));
        return;
    }

    const ControlActionResult outcome = m_actionHandler(ControlActionRequest{action, command});
    if (outcome.ok) {
        sendJsonResponse(socket, context, 200, detail::makePeerIdentityPayload(m_config, true));
    } else {
        sendJsonResponse(socket, context, 400,
                         detail::makePeerIdentityPayload(m_config, false, outcome.error));
    }
}

void ControlServer::sendJsonResponse(QTcpSocket* socket, ConnectionContext& context, int statusCode,
                                     const QJsonObject& payload, bool deferShutdown) {
    if (context.responded) {
        return;
    }
    context.responded = true;
    if (context.readTimer) {
        context.readTimer->stop();
    }

    const QByteArray wireBytes = detail::formatHttpJsonResponse(statusCode, payload);
    socket->write(wireBytes);
    socket->flush();

    if (deferShutdown && m_shutdownHandler) {
        auto fired = std::make_shared<bool>(false);
        auto triggerShutdown = [this, fired]() {
            if (*fired) {
                return;
            }
            *fired = true;
            if (m_shutdownHandler) {
                m_shutdownHandler();
            }
        };
        context.onDisconnected = triggerShutdown;
        socket->disconnectFromHost();
        QTimer::singleShot(kShutdownFlushFallbackMs, this, std::move(triggerShutdown));
        return;
    }

    socket->disconnectFromHost();
}

void ControlServer::detachSocket(QTcpSocket* socket) {
    if (socket == nullptr) {
        return;
    }
    std::function<void()> onDisconnected;
    if (const auto it = m_connections.find(socket); it != m_connections.end()) {
        if (it.value()) {
            if (it.value()->readTimer) {
                it.value()->readTimer->stop();
            }
            onDisconnected = std::move(it.value()->onDisconnected);
        }
        m_connections.erase(it);
    }
    QObject::disconnect(socket, nullptr, this, nullptr);
    socket->deleteLater();
    if (onDisconnected) {
        QTimer::singleShot(0, this, std::move(onDisconnected));
    }
}

} // namespace snow_shot::fastwindow
