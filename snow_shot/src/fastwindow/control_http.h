// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_CONTROL_HTTP_H
#define SNOW_SHOT_FASTWINDOW_CONTROL_HTTP_H

#include "snow_shot/fastwindow/control_server.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

namespace snow_shot::fastwindow::detail {

inline constexpr qsizetype kMaxHeaderBytes = 65536;
inline constexpr qsizetype kMaxBodyBytes = 65536;

enum class HttpParseStatus {
    Incomplete,
    Ready,
    ImmediateError,
};

struct ParsedControlHttp {
    HttpParseStatus status = HttpParseStatus::Incomplete;
    int errorStatusCode = 0;
    QJsonObject errorPayload;
    QByteArray body;
};

[[nodiscard]] QJsonObject makePeerIdentityPayload(const ControlServerConfig& config, bool ok,
                                                  const QString& error = {});
[[nodiscard]] QByteArray formatHttpJsonResponse(int statusCode, const QJsonObject& payload);
[[nodiscard]] ParsedControlHttp parseControlHttpBuffer(const QByteArray& buffer,
                                                       const QString& expectedToken);

} // namespace snow_shot::fastwindow::detail

#endif // SNOW_SHOT_FASTWINDOW_CONTROL_HTTP_H
