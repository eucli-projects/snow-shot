// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_TESTS_FASTWINDOW_TEST_SUPPORT_H
#define SNOW_SHOT_TESTS_FASTWINDOW_TEST_SUPPORT_H

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>

#include <cstdlib>
#include <iostream>

namespace snow_shot::fastwindow::tests {

inline void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

inline QString sampleAbsPath(const QString& leaf) {
#ifdef Q_OS_WIN
    return QStringLiteral("C:/fw-test-root/") + leaf;
#else
    return QStringLiteral("/tmp/fw-test-root/") + leaf;
#endif
}

inline void writeUtf8File(const QString& path, const QByteArray& bytes) {
    require(QDir().mkpath(QFileInfo(path).absolutePath()), "create parent directory for fixture");
    QFile file(path);
    require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "open fixture file");
    require(file.write(bytes) == bytes.size(), "write fixture file");
}

void runControlServerHttpTests();

} // namespace snow_shot::fastwindow::tests

#endif // SNOW_SHOT_TESTS_FASTWINDOW_TEST_SUPPORT_H
