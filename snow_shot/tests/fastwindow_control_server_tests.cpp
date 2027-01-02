// SPDX-License-Identifier: GPL-3.0-or-later
#include "fastwindow_test_support.h"

#include "snow_shot/fastwindow/control_server.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QTcpSocket>

namespace snow_shot::fastwindow::tests {
namespace {

struct HttpTestResponse {
    int statusCode = 0;
    QByteArray body;
    QJsonObject json;
};

HttpTestResponse sendRawHttp(quint16 port, const QByteArray& rawRequest) {
    QTcpSocket socket;
    socket.connectToHost(QStringLiteral("127.0.0.1"), port);
    QElapsedTimer timer;
    timer.start();
    while (socket.state() != QAbstractSocket::ConnectedState && timer.elapsed() < 3000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    require(socket.state() == QAbstractSocket::ConnectedState, "connect to ControlServer");
    require(socket.write(rawRequest) == rawRequest.size(), "write raw HTTP request");
    socket.flush();

    QByteArray rawResponse;
    while (timer.elapsed() < 3000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        rawResponse.append(socket.readAll());
        if (socket.state() == QAbstractSocket::UnconnectedState) {
            rawResponse.append(socket.readAll());
            break;
        }
    }

    const qsizetype sep = rawResponse.indexOf("\r\n\r\n");
    require(sep > 0, "HTTP response must contain CRLF header separator");
    const QByteArray head = rawResponse.left(sep);
    const qsizetype firstEol = head.indexOf("\r\n");
    const QList<QByteArray> statusParts =
        (firstEol > 0 ? head.left(firstEol) : head).split(' ');
    require(statusParts.size() >= 2, "HTTP response status line must have status code");

    HttpTestResponse resp;
    bool statusOk = false;
    resp.statusCode = statusParts.at(1).toInt(&statusOk);
    require(statusOk, "HTTP status code must be integer");
    resp.body = rawResponse.mid(sep + 4);
    const QJsonDocument doc = QJsonDocument::fromJson(resp.body);
    if (doc.isObject()) {
        resp.json = doc.object();
    }
    return resp;
}

QByteArray buildHttpRequest(const QString& method, const QString& path, const QString& token,
                            const QByteArray& body, qsizetype contentLengthOverride = -1) {
    const qsizetype len = contentLengthOverride >= 0 ? contentLengthOverride : body.size();
    QByteArray req = QStringLiteral("%1 %2 HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                                    "Content-Type: application/json\r\n"
                                    "Content-Length: %3\r\nConnection: close\r\n")
                         .arg(method, path)
                         .arg(len)
                         .toUtf8();
    if (!token.isEmpty()) {
        req.append(QStringLiteral("X-FW-Control-Token: %1\r\n").arg(token).toUtf8());
    }
    req.append("\r\n");
    req.append(body);
    return req;
}

} // namespace

void runControlServerHttpTests() {
    ControlServerConfig cfg;
    cfg.appId = QStringLiteral("snow-shot");
    cfg.serverId = QStringLiteral("fw-control");
    cfg.tokenPrefix = QStringLiteral("snow-shot-control");
    cfg.announceToStdout = false;

    ControlServer server(cfg);
    QStringList receivedActions;
    QStringList receivedCommands;
    bool shutdownFired = false;
    server.setActionHandler([&](const ControlActionRequest& req) -> ControlActionResult {
        receivedActions.push_back(req.action);
        receivedCommands.push_back(req.command);
        return {true, {}};
    });
    server.setShutdownHandler([&]() { shutdownFired = true; });

    QString startError;
    require(server.start(&startError) && server.port() > 0 &&
                server.token().startsWith(u"snow-shot-control-"),
            "ControlServer binds ephemeral localhost port with random token");

    const quint16 port = server.port();
    const QString token = server.token();

    require(sendRawHttp(port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/other"),
                                               token, "{}"))
                    .statusCode == 404,
            "wrong path returns 404");

    require(sendRawHttp(port, buildHttpRequest(QStringLiteral("GET"), QStringLiteral("/control"),
                                               token, {}))
                    .statusCode == 405,
            "wrong method returns 405");

    require(sendRawHttp(port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"),
                                               QString(), "{}"))
                    .statusCode == 401,
            "missing token returns 401");
    require(sendRawHttp(port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"),
                                               QStringLiteral("wrong-token"), "{}"))
                    .statusCode == 401,
            "wrong token returns 401");

    require(sendRawHttp(port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"),
                                               token, QByteArray(16, 'a'), 65537))
                    .statusCode == 413,
            "body > 64 KiB returns 413");

    const auto badJson = sendRawHttp(
        port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"), token, "{bad"));
    require(badJson.statusCode == 400 &&
                badJson.json.value(QStringLiteral("appId")).toString() == u"snow-shot" &&
                badJson.json.value(QStringLiteral("serverId")).toString() == u"fw-control" &&
                badJson.json.value(QStringLiteral("protocolVersion")).toInt() == 1,
            "malformed JSON returns 400 with peer identity");

    const auto badAction =
        sendRawHttp(port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"),
                                           token, R"({"action":"unknown-op"})"));
    require(badAction.statusCode == 400 &&
                !badAction.json.value(QStringLiteral("ok")).toBool(true) &&
                badAction.json.value(QStringLiteral("appId")).toString() == u"snow-shot" &&
                badAction.json.value(QStringLiteral("serverId")).toString() == u"fw-control" &&
                badAction.json.value(QStringLiteral("protocolVersion")).toInt() == 1,
            "unknown action returns 400 with peer identity");

    const auto badCmd = sendRawHttp(
        port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"), token,
                               R"({"action":"show","command":"invalid-cmd"})"));
    require(badCmd.statusCode == 400 &&
                badCmd.json.value(QStringLiteral("appId")).toString() == u"snow-shot",
            "unknown command returns 400 with peer identity");

    const auto caps =
        sendRawHttp(port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"),
                                           token, R"({"action":"describeCapabilities"})"));
    require(caps.statusCode == 200 && caps.json.value(QStringLiteral("ok")).toBool() &&
                caps.json.value(QStringLiteral("capabilities")).isArray() &&
                caps.json.value(QStringLiteral("capabilities")).toArray().isEmpty(),
            "describeCapabilities returns 200 with empty capabilities array");

    const auto shortcuts =
        sendRawHttp(port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"),
                                           token, R"({"action":"describeHostShortcuts"})"));
    const QJsonArray hostShortcuts =
        shortcuts.json.value(QStringLiteral("hostShortcuts")).toArray();
    require(shortcuts.statusCode == 200 && hostShortcuts.size() == 2 &&
                hostShortcuts.at(0).toObject().value(QStringLiteral("id")).toString() ==
                    u"open-main" &&
                hostShortcuts.at(1).toObject().value(QStringLiteral("id")).toString() ==
                    u"open-settings",
            "describeHostShortcuts returns exact 2 commands");

    require(sendRawHttp(port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"),
                                               token,
                                               R"({"action":"show","command":"open-settings"})"))
                    .statusCode == 200,
            "show with open-settings succeeds");
    require(sendRawHttp(port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"),
                                               token, R"({"action":"hide"})"))
                    .statusCode == 200,
            "hide succeeds");
    require(sendRawHttp(port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"),
                                               token, R"({"action":"toggle"})"))
                    .statusCode == 200,
            "toggle succeeds");
    require(receivedActions == QStringList{QStringLiteral("show"), QStringLiteral("hide"),
                                           QStringLiteral("toggle")} &&
                receivedCommands.at(0) == u"open-settings",
            "action handler received show/hide/toggle in order");

    require(!shutdownFired, "shutdown not fired before close");
    const auto closeResp =
        sendRawHttp(port, buildHttpRequest(QStringLiteral("POST"), QStringLiteral("/control"),
                                           token, R"({"action":"close"})"));
    require(closeResp.statusCode == 200 && closeResp.json.value(QStringLiteral("ok")).toBool(),
            "close returns HTTP 200 before shutdown");

    QElapsedTimer waitShutdown;
    waitShutdown.start();
    while (!shutdownFired && waitShutdown.elapsed() < 1000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    require(shutdownFired, "async shutdown callback fires after 200 close response");
    server.stop();
}

} // namespace snow_shot::fastwindow::tests
