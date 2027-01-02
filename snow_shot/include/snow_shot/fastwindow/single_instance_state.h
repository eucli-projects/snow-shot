// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_SINGLE_INSTANCE_STATE_H
#define SNOW_SHOT_FASTWINDOW_SINGLE_INSTANCE_STATE_H

#include "snow_shot/fastwindow/fw_args.h"

#include <QByteArray>
#include <QLatin1StringView>
#include <QString>
#include <QtTypes>

#include <optional>

namespace snow_shot::fastwindow {

inline constexpr QLatin1StringView kSingleInstanceServerId("single-instance");
inline constexpr QLatin1StringView kFwControlServerId("fw-control");
inline constexpr int kControlProtocolVersion = 1;

struct SingleInstanceRecord {
    QString appId;
    QString desktopIdentifier;
    QString serverId;
    QString addr;
    QString token;
    qint64 pid = 0;
    qint64 updatedAt = 0;

    bool operator==(const SingleInstanceRecord&) const = default;
};

enum class ForwardOutcome {
    NotFound,
    Forwarded,
    RejectedByPrimary,
};

[[nodiscard]] bool parseLoopbackAddress(const QString& addr, QString* hostOut = nullptr,
                                        quint16* portOut = nullptr);
[[nodiscard]] QString computeForwardedAction(const FwArgs& fwArgs);
[[nodiscard]] QByteArray serializeSingleInstanceRecord(const SingleInstanceRecord& record);
[[nodiscard]] std::optional<SingleInstanceRecord>
parseAndValidateSingleInstanceRecord(const QByteArray& bytes,
                                     const QString& expectedDesktopIdentifier);
[[nodiscard]] bool writeSingleInstanceStateFile(const QString& path,
                                                const SingleInstanceRecord& record,
                                                QString* error = nullptr);
void removeSingleInstanceStateIfOwned(const QString& path, const QString& expectedDesktopIdentifier,
                                      const QString& ownedToken, qint64 ownedPid);
void removeSingleInstanceStateIfTokenMatches(const QString& path, const QString& expectedToken);
[[nodiscard]] ForwardOutcome tryForwardExistingInstance(const QString& statePath,
                                                        const QString& expectedDesktopIdentifier,
                                                        const FwArgs& fwArgs);

} // namespace snow_shot::fastwindow

#endif // SNOW_SHOT_FASTWINDOW_SINGLE_INSTANCE_STATE_H
