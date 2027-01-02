// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/fastwindow/atomic_io.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>

#include <atomic>
#include <cstdio>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <unistd.h>
#endif

namespace snow_shot::fastwindow {
namespace {

std::atomic<quint64> g_tempSequence{0};
QBasicMutex g_stdoutMutex;
QBasicMutex g_stderrMutex;

qint64 currentProcessId() {
#ifdef Q_OS_WIN
    return static_cast<qint64>(GetCurrentProcessId());
#else
    return static_cast<qint64>(getpid());
#endif
}

bool writeStdHandleUtf8(const QByteArray& bytes, bool isErrorStream) {
    if (bytes.isEmpty()) {
        return true;
    }
    QMutexLocker<QBasicMutex> locker(isErrorStream ? &g_stderrMutex : &g_stdoutMutex);
#ifdef Q_OS_WIN
    const DWORD stdId = isErrorStream ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE;
    const HANDLE handle = GetStdHandle(stdId);
    if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
        const char* cursor = bytes.constData();
        qsizetype remaining = bytes.size();
        while (remaining > 0) {
            const DWORD chunk = static_cast<DWORD>(
                remaining > static_cast<qsizetype>(65536) ? 65536 : remaining);
            DWORD written = 0;
            if (WriteFile(handle, cursor, chunk, &written, nullptr) == 0 || written == 0) {
                break;
            }
            cursor += written;
            remaining -= static_cast<qsizetype>(written);
        }
        if (GetFileType(handle) == FILE_TYPE_DISK) {
            FlushFileBuffers(handle);
        }
        if (remaining == 0) {
            return true;
        }
    }
#endif
    FILE* stream = isErrorStream ? stderr : stdout;
    if (stream == nullptr) {
        return false;
    }
    const size_t expected = static_cast<size_t>(bytes.size());
    const size_t written = std::fwrite(bytes.constData(), 1, expected, stream);
    std::fflush(stream);
    return written == expected;
}

} // namespace

bool writeFileAtomic(const QString& path, const QByteArray& bytes, QString* error) {
    if (path.trimmed().isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("目标文件路径为空");
        }
        return false;
    }
    const QFileInfo targetInfo(path);
    const QString parentDir = targetInfo.absolutePath();
    if (!QDir().mkpath(parentDir)) {
        if (error != nullptr) {
            *error = QStringLiteral("无法创建目录: ") + parentDir;
        }
        return false;
    }

    const quint64 seq = g_tempSequence.fetch_add(1, std::memory_order_relaxed) + 1;
    const QString tempPath =
        QStringLiteral("%1.%2.%3.%4.tmp")
            .arg(path)
            .arg(currentProcessId())
            .arg(QDateTime::currentMSecsSinceEpoch())
            .arg(seq);

    {
        QFile tempFile(tempPath);
        if (!tempFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            if (error != nullptr) {
                *error = QStringLiteral("无法创建临时文件 %1: %2")
                             .arg(tempPath, tempFile.errorString());
            }
            return false;
        }
        if (tempFile.write(bytes) != bytes.size() || !tempFile.flush()) {
            const QString writeError = tempFile.errorString();
            tempFile.close();
            QFile::remove(tempPath);
            if (error != nullptr) {
                *error = QStringLiteral("写入临时文件 %1 失败: %2").arg(tempPath, writeError);
            }
            return false;
        }
        tempFile.close();
    }

#ifdef Q_OS_WIN
    const std::wstring srcWide = QDir::toNativeSeparators(tempPath).toStdWString();
    const std::wstring dstWide = QDir::toNativeSeparators(path).toStdWString();
    if (MoveFileExW(srcWide.c_str(), dstWide.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        const DWORD lastErr = GetLastError();
        QFile::remove(tempPath);
        if (error != nullptr) {
            *error = QStringLiteral("原子替换文件 %1 失败 (Win32 error %2)")
                         .arg(path)
                         .arg(static_cast<qulonglong>(lastErr));
        }
        return false;
    }
    return true;
#else
    const QByteArray srcEncoded = QFile::encodeName(tempPath);
    const QByteArray dstEncoded = QFile::encodeName(path);
    if (std::rename(srcEncoded.constData(), dstEncoded.constData()) != 0) {
        QFile::remove(tempPath);
        if (error != nullptr) {
            *error = QStringLiteral("原子替换文件 %1 失败").arg(path);
        }
        return false;
    }
    return true;
#endif
}

bool writeStdoutNdjson(const QJsonObject& object) {
    QByteArray line = QJsonDocument(object).toJson(QJsonDocument::Compact);
    line.append('\n');
    return writeStdHandleUtf8(line, false);
}

bool writeStderrUtf8(const QString& text) {
    return writeStdHandleUtf8(text.toUtf8(), true);
}

} // namespace snow_shot::fastwindow
