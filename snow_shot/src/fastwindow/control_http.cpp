// SPDX-License-Identifier: GPL-3.0-or-later
#include "control_http.h"

#include "snow_shot/fastwindow/single_instance_state.h"

#include <QJsonDocument>
#include <QList>
#include <QRandomGenerator>
#include <QStringList>

#include <array>

namespace snow_shot::fastwindow {
namespace {

const char* httpReasonPhrase(int statusCode) {
    switch (statusCode) {
    case 200:
        return "OK";
    case 400:
        return "Bad Request";
    case 401:
        return "Unauthorized";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 408:
        return "Request Timeout";
    case 413:
        return "Payload Too Large";
    default:
        return "Internal Server Error";
    }
}

detail::ParsedControlHttp makeHttpError(int statusCode, const QString& error) {
    detail::ParsedControlHttp result;
    result.status = detail::HttpParseStatus::ImmediateError;
    result.errorStatusCode = statusCode;
    result.errorPayload = QJsonObject{
        {QStringLiteral("ok"), false},
        {QStringLiteral("error"), error},
    };
    return result;
}

} // namespace

QVector<AppCommandDescriptor> availableCommands() {
    return {
        {QStringLiteral("open-main"), QStringLiteral("打开 Snow Shot 主窗口")},
        {QStringLiteral("open-settings"), QStringLiteral("打开 Snow Shot 设置")},
    };
}

QJsonArray availableCommandsJson() {
    QJsonArray array;
    for (const AppCommandDescriptor& command : availableCommands()) {
        array.push_back(QJsonObject{
            {QStringLiteral("id"), command.id},
            {QStringLiteral("title"), command.title},
        });
    }
    return array;
}

bool isKnownCommand(const QString& command) {
    const QString trimmed = command.trimmed();
    for (const AppCommandDescriptor& item : availableCommands()) {
        if (item.id == trimmed) {
            return true;
        }
    }
    return false;
}

QString generateControlToken(QStringView prefix) {
    std::array<quint32, 8> words{};
    QRandomGenerator::system()->fillRange(words.data(), static_cast<qsizetype>(words.size()));
    QByteArray raw(static_cast<qsizetype>(words.size() * sizeof(quint32)), Qt::Uninitialized);
    for (size_t i = 0; i < words.size(); ++i) {
        const quint32 word = words[i];
        const qsizetype base = static_cast<qsizetype>(i * 4);
        raw[base] = static_cast<char>((word >> 24U) & 0xFFU);
        raw[base + 1] = static_cast<char>((word >> 16U) & 0xFFU);
        raw[base + 2] = static_cast<char>((word >> 8U) & 0xFFU);
        raw[base + 3] = static_cast<char>(word & 0xFFU);
    }
    return prefix.toString() + u'-' + QString::fromLatin1(raw.toHex());
}

namespace detail {

QJsonObject makePeerIdentityPayload(const ControlServerConfig& config, bool ok,
                                    const QString& error) {
    QJsonObject obj{
        {QStringLiteral("ok"), ok},
        {QStringLiteral("appId"), config.appId},
        {QStringLiteral("serverId"), config.serverId},
        {QStringLiteral("protocolVersion"), kControlProtocolVersion},
    };
    if (!error.isEmpty()) {
        obj.insert(QStringLiteral("error"), error);
    }
    return obj;
}

QByteArray formatHttpJsonResponse(int statusCode, const QJsonObject& payload) {
    const QByteArray bodyBytes = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    QByteArray response =
        QStringLiteral("HTTP/1.1 %1 %2\r\n"
                       "Content-Type: application/json\r\n"
                       "Content-Length: %3\r\n"
                       "Connection: close\r\n\r\n")
            .arg(statusCode)
            .arg(QLatin1StringView(httpReasonPhrase(statusCode)))
            .arg(bodyBytes.size())
            .toLatin1();
    response.append(bodyBytes);
    return response;
}

ParsedControlHttp parseControlHttpBuffer(const QByteArray& buffer, const QString& expectedToken) {
    const qsizetype headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        if (buffer.size() > kMaxHeaderBytes) {
            return makeHttpError(413, QStringLiteral("控制请求体超出大小上限"));
        }
        return {};
    }

    const QByteArray headerBlock = buffer.left(headerEnd);
    const QList<QByteArray> headerLines = headerBlock.split('\n');
    if (headerLines.isEmpty()) {
        return makeHttpError(400, QStringLiteral("控制请求为空"));
    }

    const QString requestLine = QString::fromLatin1(headerLines.at(0)).trimmed();
    const QStringList parts = requestLine.split(u' ', Qt::SkipEmptyParts);
    if (parts.size() < 2) {
        return makeHttpError(400, QStringLiteral("请求行格式无效"));
    }
    const QString method = parts.at(0);
    const QString path = parts.at(1);

    QString tokenValue;
    qsizetype contentLength = 0;
    bool hasContentLength = false;
    bool invalidContentLength = false;
    for (qsizetype i = 1; i < headerLines.size(); ++i) {
        const QByteArray line = headerLines.at(i).trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0) {
            continue;
        }
        const QByteArray key = line.left(colon).trimmed().toLower();
        const QByteArray val = line.mid(colon + 1).trimmed();
        if (key == "x-fw-control-token") {
            tokenValue = QString::fromUtf8(val);
        } else if (key == "content-length") {
            bool ok = false;
            const qlonglong parsed = QString::fromLatin1(val).toLongLong(&ok, 10);
            if (!ok || parsed < 0) {
                invalidContentLength = true;
            } else {
                contentLength = parsed > static_cast<qlonglong>(kMaxBodyBytes)
                                    ? kMaxBodyBytes + 1
                                    : static_cast<qsizetype>(parsed);
                hasContentLength = true;
            }
        }
    }

    // Enforce exact check order: path -> method -> token -> body cap -> JSON/dispatch.
    if (path != u"/control") {
        return makeHttpError(404, QStringLiteral("控制入口不存在"));
    }
    if (method != u"POST") {
        return makeHttpError(405, QStringLiteral("控制入口只接受 POST"));
    }
    if (tokenValue != expectedToken) {
        return makeHttpError(401, QStringLiteral("控制令牌无效"));
    }
    if (invalidContentLength) {
        return makeHttpError(400, QStringLiteral("Content-Length 无效"));
    }

    const qsizetype bodyOffset = headerEnd + 4;
    const qsizetype receivedBodyBytes = buffer.size() - bodyOffset;
    if ((hasContentLength && contentLength > kMaxBodyBytes) || receivedBodyBytes > kMaxBodyBytes) {
        return makeHttpError(413, QStringLiteral("控制请求体超出大小上限"));
    }
    if (hasContentLength && receivedBodyBytes < contentLength) {
        return {};
    }

    ParsedControlHttp ready;
    ready.status = HttpParseStatus::Ready;
    ready.body = hasContentLength ? buffer.mid(bodyOffset, contentLength) : buffer.mid(bodyOffset);
    return ready;
}

} // namespace detail
} // namespace snow_shot::fastwindow
