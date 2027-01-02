// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/fastwindow/fw_args.h"

#include <QStringView>

#include <limits>

namespace snow_shot::fastwindow {
namespace {

bool isValidAction(QStringView value) {
    return value == u"toggle" || value == u"show" || value == u"hide" || value == u"close";
}

bool isValidMode(QStringView value) {
    return value == u"default" || value == u"window" || value == u"top";
}

std::optional<int> parseStrictInt32(const QString& raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) {
        return std::nullopt;
    }
    bool ok = false;
    const qlonglong parsed = trimmed.toLongLong(&ok, 10);
    if (!ok) {
        return std::nullopt;
    }
    if (parsed < static_cast<qlonglong>(std::numeric_limits<int>::min()) ||
        parsed > static_cast<qlonglong>(std::numeric_limits<int>::max())) {
        return std::nullopt;
    }
    return static_cast<int>(parsed);
}

bool isValueFlag(QStringView flag) {
    return flag == u"--fw-action" || flag == u"--fw-mode" || flag == u"--fw-command" ||
           flag == u"--fw-x" || flag == u"--fw-y" || flag == u"--fw-width" ||
           flag == u"--fw-height" || flag == u"--instance" || flag == u"--data-dir";
}

bool hasValueFlagPrefix(const QString& token, QStringView flag) {
    return token.size() > flag.size() && token.startsWith(flag) &&
           token.at(flag.size()) == QLatin1Char('=');
}

bool isFastWindowInlineValueArg(const QString& token) {
    return hasValueFlagPrefix(token, u"--fw-action") || hasValueFlagPrefix(token, u"--fw-mode") ||
           hasValueFlagPrefix(token, u"--fw-command") || hasValueFlagPrefix(token, u"--fw-x") ||
           hasValueFlagPrefix(token, u"--fw-y") || hasValueFlagPrefix(token, u"--fw-width") ||
           hasValueFlagPrefix(token, u"--fw-height") || hasValueFlagPrefix(token, u"--instance") ||
           hasValueFlagPrefix(token, u"--data-dir");
}

bool takeFlagValue(const QStringList& arguments, qsizetype& index, QStringView flag,
                   QString* valueOut) {
    const QString& token = arguments.at(index);
    if (hasValueFlagPrefix(token, flag)) {
        *valueOut = token.mid(flag.size() + 1);
        return true;
    }
    if (token != flag) {
        return false;
    }
    if (index + 1 < arguments.size() && !arguments.at(index + 1).startsWith(u"--")) {
        ++index;
        *valueOut = arguments.at(index);
        return true;
    }
    *valueOut = QString();
    return true;
}

} // namespace

FwArgs parseFwArgs(const QStringList& arguments) {
    FwArgs parsed;
    for (qsizetype i = 0; i < arguments.size(); ++i) {
        const QString& token = arguments.at(i);
        if (token == u"--fw-launched") {
            parsed.launched = true;
            continue;
        }
        QString value;
        if (takeFlagValue(arguments, i, u"--fw-action", &value)) {
            const QString trimmed = value.trimmed();
            if (isValidAction(trimmed)) {
                parsed.action = trimmed;
            }
            continue;
        }
        if (takeFlagValue(arguments, i, u"--fw-mode", &value)) {
            const QString trimmed = value.trimmed();
            if (isValidMode(trimmed)) {
                parsed.mode = trimmed;
            }
            continue;
        }
        if (takeFlagValue(arguments, i, u"--fw-command", &value)) {
            const QString trimmed = value.trimmed();
            if (!trimmed.isEmpty() && !trimmed.startsWith(u"--")) {
                parsed.command = trimmed;
            }
            continue;
        }
        if (takeFlagValue(arguments, i, u"--fw-x", &value)) {
            if (const auto coord = parseStrictInt32(value)) {
                parsed.x = *coord;
            }
            continue;
        }
        if (takeFlagValue(arguments, i, u"--fw-y", &value)) {
            if (const auto coord = parseStrictInt32(value)) {
                parsed.y = *coord;
            }
            continue;
        }
        if (takeFlagValue(arguments, i, u"--fw-width", &value)) {
            if (const auto dim = parseStrictInt32(value); dim && *dim > 0) {
                parsed.width = *dim;
            }
            continue;
        }
        if (takeFlagValue(arguments, i, u"--fw-height", &value)) {
            if (const auto dim = parseStrictInt32(value); dim && *dim > 0) {
                parsed.height = *dim;
            }
            continue;
        }
    }
    return parsed;
}

QStringList stripFastWindowArgs(const QStringList& arguments) {
    QStringList remaining;
    remaining.reserve(arguments.size());
    for (qsizetype i = 0; i < arguments.size(); ++i) {
        const QString& token = arguments.at(i);
        if (token == u"--fw-launched" || isFastWindowInlineValueArg(token)) {
            continue;
        }
        if (isValueFlag(token)) {
            if (i + 1 < arguments.size() && !arguments.at(i + 1).startsWith(u"--")) {
                ++i;
            }
            continue;
        }
        remaining.push_back(token);
    }
    return remaining;
}

} // namespace snow_shot::fastwindow
