// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_ATOMIC_IO_H
#define SNOW_SHOT_FASTWINDOW_ATOMIC_IO_H

#include <QByteArray>
#include <QJsonObject>
#include <QString>

namespace snow_shot::fastwindow {

[[nodiscard]] bool writeFileAtomic(const QString& path, const QByteArray& bytes,
                                   QString* error = nullptr);
bool writeStdoutNdjson(const QJsonObject& object);
bool writeStderrUtf8(const QString& text);

} // namespace snow_shot::fastwindow

#endif // SNOW_SHOT_FASTWINDOW_ATOMIC_IO_H
