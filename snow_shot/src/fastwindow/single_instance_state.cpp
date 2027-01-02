// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/fastwindow/single_instance_state.h"

#include "snow_shot/fastwindow/atomic_io.h"
#include "snow_shot/fastwindow/launch_config.h"

#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <cmath>
#include <limits>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <winhttp.h>
#endif

namespace snow_shot::fastwindow {
namespace {

bool extractPositiveInt64(const QJsonObject& obj, QLatin1StringView key, qint64* valueOut) {
    const QJsonValue val = obj.value(key);
    if (!val.isDouble()) {
        return false;
    }
    const double number = val.toDouble();
    if (!std::isfinite(number) || std::floor(number) != number || number <= 0.0 ||
        number > static_cast<double>(std::numeric_limits<qint64>::max() / 2)) {
        return false;
    }
    *valueOut = static_cast<qint64>(number);
    return true;
}

#ifdef Q_OS_WIN
constexpr int kForwardTimeoutMs = 2000;
constexpr qsizetype kMaxForwardResponseBytes = 65536;

bool peerIdentityMatches(const QJsonObject& obj) {
    const QJsonValue versionVal = obj.value(QStringLiteral("protocolVersion"));
    if (!versionVal.isDouble() || versionVal.toInt(-1) != kControlProtocolVersion) {
        return false;
    }
    return obj.value(QStringLiteral("appId")).toString() == kAppId &&
           obj.value(QStringLiteral("serverId")).toString() == kSingleInstanceServerId;
}

class WinHttpHandle final {
  public:
    explicit WinHttpHandle(HINTERNET handle = nullptr) : m_handle(handle) {}
    ~WinHttpHandle() {
        if (m_handle != nullptr) {
            WinHttpCloseHandle(m_handle);
        }
    }

    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;

    [[nodiscard]] HINTERNET get() const {
        return m_handle;
    }
    explicit operator bool() const {
        return m_handle != nullptr;
    }

  private:
    HINTERNET m_handle = nullptr;
};

struct SyncHttpResponse {
    bool connected = false;
    int statusCode = 0;
    QByteArray body;
};

SyncHttpResponse postControlWinHttp(const QString& host, quint16 port, const QString& token,
                                    const QByteArray& jsonBody) {
    SyncHttpResponse response;
    WinHttpHandle session(WinHttpOpen(L"snow-shot-single-instance/1.0",
                                      WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                                      WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        return response;
    }
    WinHttpSetTimeouts(session.get(), kForwardTimeoutMs, kForwardTimeoutMs, kForwardTimeoutMs,
                       kForwardTimeoutMs);

    const std::wstring wideHost = host.toStdWString();
    WinHttpHandle connection(
        WinHttpConnect(session.get(), wideHost.c_str(), static_cast<INTERNET_PORT>(port), 0));
    if (!connection) {
        return response;
    }

    WinHttpHandle request(WinHttpOpenRequest(connection.get(), L"POST", L"/control", nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0));
    if (!request) {
        return response;
    }

    const std::wstring headers =
        (QStringLiteral("Content-Type: application/json\r\nX-FW-Control-Token: ") + token +
         QStringLiteral("\r\nConnection: close\r\n"))
            .toStdWString();

    QByteArray requestBody = jsonBody;
    const DWORD bodyLen = static_cast<DWORD>(requestBody.size());
    LPVOID bodyPtr = bodyLen > 0 ? static_cast<LPVOID>(requestBody.data()) : WINHTTP_NO_REQUEST_DATA;
    if (WinHttpSendRequest(request.get(), headers.c_str(), static_cast<DWORD>(headers.size()),
                           bodyPtr, bodyLen, bodyLen, 0) == 0) {
        return response;
    }
    if (WinHttpReceiveResponse(request.get(), nullptr) == 0) {
        return response;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (WinHttpQueryHeaders(request.get(),
                            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                            WINHTTP_NO_HEADER_INDEX) == 0) {
        return response;
    }

    response.connected = true;
    response.statusCode = static_cast<int>(status);

    for (;;) {
        DWORD available = 0;
        if (WinHttpQueryDataAvailable(request.get(), &available) == 0 || available == 0) {
            break;
        }
        const qsizetype remainingCap = kMaxForwardResponseBytes - response.body.size();
        if (remainingCap <= 0) {
            break;
        }
        const DWORD toRead =
            static_cast<DWORD>(static_cast<qsizetype>(available) > remainingCap
                                   ? remainingCap
                                   : static_cast<qsizetype>(available));
        QByteArray chunk(static_cast<qsizetype>(toRead), Qt::Uninitialized);
        DWORD readBytes = 0;
        if (WinHttpReadData(request.get(), chunk.data(), toRead, &readBytes) == 0 ||
            readBytes == 0) {
            break;
        }
        chunk.truncate(static_cast<qsizetype>(readBytes));
        response.body.append(chunk);
    }
    return response;
}
#endif

} // namespace

bool parseLoopbackAddress(const QString& addr, QString* hostOut, quint16* portOut) {
    const QString trimmed = addr.trimmed();
    const qsizetype colonIndex = trimmed.lastIndexOf(u':');
    if (colonIndex <= 0 || colonIndex + 1 >= trimmed.size()) {
        return false;
    }
    QString hostPart = trimmed.left(colonIndex);
    const QString portPart = trimmed.mid(colonIndex + 1);
    if (hostPart.startsWith(u'[') && hostPart.endsWith(u']') && hostPart.size() > 2) {
        hostPart = hostPart.mid(1, hostPart.size() - 2);
    }

    QHostAddress parsedHost;
    if (!parsedHost.setAddress(hostPart) || !parsedHost.isLoopback()) {
        return false;
    }

    bool portOk = false;
    const uint parsedPort = portPart.toUInt(&portOk, 10);
    if (!portOk || parsedPort == 0 || parsedPort > 65535U) {
        return false;
    }
    if (hostOut != nullptr) {
        *hostOut = hostPart;
    }
    if (portOut != nullptr) {
        *portOut = static_cast<quint16>(parsedPort);
    }
    return true;
}

QString computeForwardedAction(const FwArgs& fwArgs) {
    if (fwArgs.action == u"hide") {
        return QStringLiteral("hide");
    }
    if (fwArgs.action == u"close" && fwArgs.launched) {
        return QStringLiteral("close");
    }
    return QStringLiteral("show");
}

QByteArray serializeSingleInstanceRecord(const SingleInstanceRecord& record) {
    const QJsonObject obj{
        {QStringLiteral("appId"), record.appId},
        {QStringLiteral("desktopIdentifier"), record.desktopIdentifier},
        {QStringLiteral("serverId"), record.serverId},
        {QStringLiteral("addr"), record.addr},
        {QStringLiteral("token"), record.token},
        {QStringLiteral("pid"), record.pid},
        {QStringLiteral("updatedAt"), record.updatedAt},
    };
    QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    payload.append('\n');
    return payload;
}

std::optional<SingleInstanceRecord>
parseAndValidateSingleInstanceRecord(const QByteArray& bytes,
                                     const QString& expectedDesktopIdentifier) {
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        return std::nullopt;
    }
    const QJsonObject obj = doc.object();
    const auto readString = [&obj](QLatin1StringView key, QString* out) {
        const QJsonValue val = obj.value(key);
        if (!val.isString()) {
            return false;
        }
        *out = val.toString();
        return true;
    };

    SingleInstanceRecord record;
    if (!readString(QLatin1StringView("appId"), &record.appId) ||
        !readString(QLatin1StringView("desktopIdentifier"), &record.desktopIdentifier) ||
        !readString(QLatin1StringView("serverId"), &record.serverId) ||
        !readString(QLatin1StringView("addr"), &record.addr) ||
        !readString(QLatin1StringView("token"), &record.token) ||
        !extractPositiveInt64(obj, QLatin1StringView("pid"), &record.pid) ||
        !extractPositiveInt64(obj, QLatin1StringView("updatedAt"), &record.updatedAt)) {
        return std::nullopt;
    }

    if (record.appId != kAppId || record.desktopIdentifier != expectedDesktopIdentifier ||
        record.serverId != kSingleInstanceServerId || record.token.trimmed().isEmpty() ||
        !parseLoopbackAddress(record.addr)) {
        return std::nullopt;
    }
    return record;
}

bool writeSingleInstanceStateFile(const QString& path, const SingleInstanceRecord& record,
                                  QString* error) {
    return writeFileAtomic(path, serializeSingleInstanceRecord(record), error);
}

void removeSingleInstanceStateIfOwned(const QString& path, const QString& expectedDesktopIdentifier,
                                      const QString& ownedToken, qint64 ownedPid) {
    QFile file(path);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return;
    }
    const auto parsed =
        parseAndValidateSingleInstanceRecord(file.readAll(), expectedDesktopIdentifier);
    file.close();
    if (parsed.has_value() && parsed->token == ownedToken && parsed->pid == ownedPid) {
        QFile::remove(path);
    }
}

void removeSingleInstanceStateIfTokenMatches(const QString& path, const QString& expectedToken) {
    QFile file(path);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (doc.isObject() && doc.object().value(QStringLiteral("token")).toString() == expectedToken) {
        QFile::remove(path);
    }
}

ForwardOutcome tryForwardExistingInstance(const QString& statePath,
                                          const QString& expectedDesktopIdentifier,
                                          const FwArgs& fwArgs) {
    if (!QFileInfo::exists(statePath)) {
        return ForwardOutcome::NotFound;
    }
    QFile file(statePath);
    if (!file.open(QIODevice::ReadOnly)) {
        QFile::remove(statePath);
        return ForwardOutcome::NotFound;
    }
    const QByteArray raw = file.readAll();
    file.close();

    const auto record = parseAndValidateSingleInstanceRecord(raw, expectedDesktopIdentifier);
    if (!record.has_value()) {
        QFile::remove(statePath);
        return ForwardOutcome::NotFound;
    }

    QString host;
    quint16 port = 0;
    if (!parseLoopbackAddress(record->addr, &host, &port)) {
        QFile::remove(statePath);
        return ForwardOutcome::NotFound;
    }

    const QString action = computeForwardedAction(fwArgs);
    QJsonObject requestObj{{QStringLiteral("action"), action}};
    if (!fwArgs.command.isEmpty()) {
        requestObj.insert(QStringLiteral("command"), fwArgs.command);
    }
    const QByteArray payload = QJsonDocument(requestObj).toJson(QJsonDocument::Compact);

#ifdef Q_OS_WIN
    if (action == u"show" && record->pid > 0) {
        AllowSetForegroundWindow(static_cast<DWORD>(record->pid));
    }
    const SyncHttpResponse response = postControlWinHttp(host, port, record->token, payload);
    if (response.connected) {
        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(response.body, &parseError);
        if (parseError.error == QJsonParseError::NoError && doc.isObject()) {
            const QJsonObject obj = doc.object();
            if (response.statusCode == 200 && obj.value(QStringLiteral("ok")).toBool(false) &&
                peerIdentityMatches(obj)) {
                return ForwardOutcome::Forwarded;
            }
            if (response.statusCode == 400 && peerIdentityMatches(obj)) {
                return ForwardOutcome::RejectedByPrimary;
            }
        }
    }
    removeSingleInstanceStateIfTokenMatches(statePath, record->token);
    return ForwardOutcome::NotFound;
#else
    static_cast<void>(host);
    static_cast<void>(port);
    static_cast<void>(payload);
    return ForwardOutcome::NotFound;
#endif
}

} // namespace snow_shot::fastwindow
