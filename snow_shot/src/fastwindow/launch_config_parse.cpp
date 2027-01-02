// SPDX-License-Identifier: GPL-3.0-or-later
#include "launch_config_parse.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>

namespace snow_shot::fastwindow::detail {
namespace {

bool isAsciiAlphaNumeric(QChar ch) {
    const char16_t code = ch.unicode();
    return (code >= u'A' && code <= u'Z') || (code >= u'a' && code <= u'z') ||
           (code >= u'0' && code <= u'9');
}

bool validateInstanceValue(const QString& raw, QStringView sourceLabel, QString* valueOut,
                           QString* errorOut) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || !isAsciiAlphaNumeric(trimmed.at(0)) ||
        trimmed.contains(QStringLiteral(".."))) {
        *errorOut =
            QStringLiteral("%1 提供的实例标识 \"%2\" 非法").arg(sourceLabel.toString(), raw);
        return false;
    }
    for (const QChar ch : trimmed) {
        if (!isValidInstanceChar(ch)) {
            *errorOut = QStringLiteral("%1 提供的实例标识 \"%2\" 含非法字符")
                            .arg(sourceLabel.toString(), raw);
            return false;
        }
    }
    *valueOut = trimmed;
    return true;
}

bool isWindowsDriveRoot(const QString& normalized) {
    return normalized.size() == 3 &&
           ((normalized.at(0) >= u'A' && normalized.at(0) <= u'Z') ||
            (normalized.at(0) >= u'a' && normalized.at(0) <= u'z')) &&
           normalized.at(1) == u':' && normalized.at(2) == u'/';
}

bool isValidAbsoluteDataDir(const QString& trimmed) {
#ifdef Q_OS_WIN
    if (trimmed.size() >= 3 &&
        ((trimmed.at(0) >= u'A' && trimmed.at(0) <= u'Z') ||
         (trimmed.at(0) >= u'a' && trimmed.at(0) <= u'z')) &&
        trimmed.at(1) == u':' && (trimmed.at(2) == u'\\' || trimmed.at(2) == u'/')) {
        return true;
    }
    if (trimmed.startsWith(QStringLiteral("\\\\"))) {
        const QString rest = trimmed.mid(2);
        const qsizetype slash = rest.indexOf(u'\\');
        if (slash <= 0 || slash + 1 >= rest.size()) {
            return false;
        }
        const QString server = rest.left(slash);
        const QString remainder = rest.mid(slash + 1);
        const qsizetype nextSep = remainder.indexOf(u'\\');
        const QString share = nextSep < 0 ? remainder : remainder.left(nextSep);
        const auto validSegment = [](const QString& seg) {
            if (seg.isEmpty()) {
                return false;
            }
            for (const QChar ch : seg) {
                if (ch == u'/' || ch == u'\\' || ch.isSpace()) {
                    return false;
                }
            }
            return true;
        };
        return validSegment(server) && validSegment(share);
    }
    return false;
#else
    return trimmed.startsWith(u'/');
#endif
}

QString normalizeAbsoluteDataDir(const QString& trimmed) {
    QString normalized = QDir::cleanPath(QDir::fromNativeSeparators(trimmed));
    while (normalized.size() > 1 && normalized.endsWith(u'/') && !isWindowsDriveRoot(normalized)) {
        normalized.chop(1);
    }
    return normalized;
}

bool validateDataDirValue(const QString& raw, QStringView sourceLabel, QString* valueOut,
                          QString* errorOut) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) {
        *errorOut = QStringLiteral("%1 提供的 dataDir 不能为空").arg(sourceLabel.toString());
        return false;
    }
    for (const QChar ch : trimmed) {
        if (ch.category() == QChar::Other_Control) {
            *errorOut = QStringLiteral("%1 提供的 dataDir 包含控制字符")
                            .arg(sourceLabel.toString());
            return false;
        }
    }
    if (!isValidAbsoluteDataDir(trimmed)) {
        *errorOut = QStringLiteral("%1 提供的 dataDir \"%2\" 必须是绝对路径")
                        .arg(sourceLabel.toString(), raw);
        return false;
    }
    *valueOut = normalizeAbsoluteDataDir(trimmed);
    return true;
}

} // namespace

bool isValidInstanceChar(QChar ch) {
    return isAsciiAlphaNumeric(ch) || ch == u'.' || ch == u'_' || ch == u'-';
}

bool loadLaunchLocalFile(const QString& appRoot, ParsedOverrides* out, QString* errorOut) {
    const QString filePath = QDir(appRoot).filePath(QString::fromLatin1(kLaunchConfigFileName));
    const QFileInfo info(filePath);
    if (!info.exists()) {
        return true;
    }
    if (!info.isFile()) {
        *errorOut = QStringLiteral("launch.local.json 不是常规文件: ") + filePath;
        return false;
    }
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        *errorOut = QStringLiteral("无法读取 launch.local.json: ") + file.errorString();
        return false;
    }
    QByteArray rawBytes = file.readAll();
    if (file.error() != QFile::NoError) {
        *errorOut = QStringLiteral("读取 launch.local.json 失败: ") + file.errorString();
        return false;
    }
    if (rawBytes.startsWith("\xEF\xBB\xBF")) {
        rawBytes.remove(0, 3);
    }
    if (!rawBytes.isValidUtf8()) {
        *errorOut = QStringLiteral("launch.local.json 不是合法 UTF-8 编码");
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(rawBytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        *errorOut = QStringLiteral("launch.local.json 不是合法 JSON 对象: ") +
                    parseError.errorString();
        return false;
    }

    const QJsonObject obj = doc.object();
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        const QString key = it.key();
        const QJsonValue val = it.value();
        if (key == u"instance") {
            if (val.isNull()) {
                continue;
            }
            if (!val.isString()) {
                *errorOut = QStringLiteral("launch.local.json 字段 instance 必须是字符串");
                return false;
            }
            QString validated;
            if (!validateInstanceValue(val.toString(), u"launch.local.json(instance)", &validated,
                                       errorOut)) {
                return false;
            }
            out->instance = validated;
        } else if (key == u"dataDir") {
            if (val.isNull()) {
                continue;
            }
            if (!val.isString()) {
                *errorOut = QStringLiteral("launch.local.json 字段 dataDir 必须是字符串");
                return false;
            }
            QString validated;
            if (!validateDataDirValue(val.toString(), u"launch.local.json(dataDir)", &validated,
                                      errorOut)) {
                return false;
            }
            out->dataDir = validated;
        } else {
            *errorOut = QStringLiteral("launch.local.json 包含未知字段: ") + key;
            return false;
        }
    }
    return true;
}

bool parseEnvOverrides(const EnvLookupFn& lookup, ParsedOverrides* out, QString* errorOut) {
    if (const auto rawInstance = lookup(kEnvInstance);
        rawInstance.has_value() && !rawInstance->trimmed().isEmpty()) {
        QString validated;
        if (!validateInstanceValue(*rawInstance, kEnvInstance, &validated, errorOut)) {
            return false;
        }
        out->instance = validated;
    }
    if (const auto rawDataDir = lookup(kEnvDataDir);
        rawDataDir.has_value() && !rawDataDir->trimmed().isEmpty()) {
        QString validated;
        if (!validateDataDirValue(*rawDataDir, kEnvDataDir, &validated, errorOut)) {
            return false;
        }
        out->dataDir = validated;
    }
    return true;
}

bool parseCliOverrides(const QStringList& arguments, ParsedOverrides* out, QString* errorOut) {
    for (qsizetype i = 0; i < arguments.size(); ++i) {
        const QString& token = arguments.at(i);
        if (token.startsWith(u"--instance=")) {
            QString validated;
            if (!validateInstanceValue(token.mid(11), u"--instance", &validated, errorOut)) {
                return false;
            }
            out->instance = validated;
        } else if (token == u"--instance") {
            if (i + 1 >= arguments.size()) {
                *errorOut = QStringLiteral("参数 --instance 缺少取值");
                return false;
            }
            ++i;
            QString validated;
            if (!validateInstanceValue(arguments.at(i), u"--instance", &validated, errorOut)) {
                return false;
            }
            out->instance = validated;
        } else if (token.startsWith(u"--data-dir=")) {
            QString validated;
            if (!validateDataDirValue(token.mid(11), u"--data-dir", &validated, errorOut)) {
                return false;
            }
            out->dataDir = validated;
        } else if (token == u"--data-dir") {
            if (i + 1 >= arguments.size()) {
                *errorOut = QStringLiteral("参数 --data-dir 缺少取值");
                return false;
            }
            ++i;
            QString validated;
            if (!validateDataDirValue(arguments.at(i), u"--data-dir", &validated, errorOut)) {
                return false;
            }
            out->dataDir = validated;
        }
    }
    return true;
}

} // namespace snow_shot::fastwindow::detail
