// SPDX-FileCopyrightText: 2027 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>
#include <cmath>
#include <limits>
#include <utility>

namespace Kwi
{
inline constexpr qsizetype QuickSelectMatcherMaximumPayloadBytes{512 * 1024};
inline constexpr qsizetype QuickSelectMatcherMaximumMatches{64};

struct QuickSelectMatcherCommand {
    QString program;
    QStringList arguments;
    bool valid{false};
};

inline QuickSelectMatcherCommand parseQuickSelectMatcherCommand(const QString &commandLine)
{
    QuickSelectMatcherCommand command;
    if (commandLine.isEmpty() || commandLine.size() > 32768 || commandLine.contains(QChar::Null)) {
        return command;
    }

    const QStringList words{QProcess::splitCommand(commandLine)};
    if (words.isEmpty() || words.size() > 33 || words.constFirst().isEmpty()) {
        return command;
    }
    qsizetype totalBytes{0};
    for (const QString &word : words) {
        if (word.contains(QChar::Null)) {
            return command;
        }
        totalBytes += word.toUtf8().size();
        if (totalBytes > 32768) {
            return command;
        }
    }

    command.program = words.constFirst();
    command.arguments = words.mid(1);
    command.valid = true;
    return command;
}

inline QByteArray quickSelectMatcherRequest(const QString &text)
{
    if (text.contains(QChar::Null)) {
        return {};
    }
    const QJsonObject root{{QStringLiteral("version"), 1}, {QStringLiteral("text"), text}};
    const QByteArray payload{QJsonDocument(root).toJson(QJsonDocument::Compact)};
    return payload.size() <= QuickSelectMatcherMaximumPayloadBytes ? payload : QByteArray{};
}

struct QuickSelectMatcherMatch {
    qsizetype start{0};
    qsizetype end{0};
    QVariantMap captures;
    QVariantMap metadata;
};

struct QuickSelectMatcherParseResult {
    QVector<QuickSelectMatcherMatch> matches;
    QString error;
    bool valid{false};
};

inline bool quickSelectMatcherCaptureName(const QString &name)
{
    if (name.isEmpty() || name.size() > 64) {
        return false;
    }
    const auto letter = [](QChar c) {
        return (c >= QLatin1Char('a') && c <= QLatin1Char('z')) || (c >= QLatin1Char('A') && c <= QLatin1Char('Z')) || c == QLatin1Char('_');
    };
    if (!letter(name.front())) {
        return false;
    }
    for (const QChar c : name) {
        if (!letter(c) && !(c >= QLatin1Char('0') && c <= QLatin1Char('9'))) {
            return false;
        }
    }
    return true;
}

inline bool quickSelectMatcherJsonValueWithinBounds(const QJsonValue &value, int depth, qsizetype &bytes)
{
    if (depth > 8) {
        return false;
    }
    if (value.isString()) {
        const QString text{value.toString()};
        if (text.contains(QChar::Null) || text.size() > 4096) {
            return false;
        }
        bytes += text.toUtf8().size();
    } else if (value.isArray()) {
        const QJsonArray array = value.toArray();
        if (array.size() > 64) {
            return false;
        }
        for (const QJsonValue &child : array) {
            if (!quickSelectMatcherJsonValueWithinBounds(child, depth + 1, bytes)) {
                return false;
            }
        }
    } else if (value.isObject()) {
        const QJsonObject object{value.toObject()};
        if (object.size() > 32) {
            return false;
        }
        for (auto it = object.cbegin(); it != object.cend(); ++it) {
            bytes += it.key().toUtf8().size();
            if (it.key().contains(QChar::Null) || !quickSelectMatcherJsonValueWithinBounds(it.value(), depth + 1, bytes)) {
                return false;
            }
        }
    } else if (!value.isNull() && !value.isBool() && !value.isDouble()) {
        return false;
    }
    return bytes <= 8192;
}

inline QuickSelectMatcherParseResult parseQuickSelectMatcherResponse(const QByteArray &response, qsizetype screenCodepoints)
{
    QuickSelectMatcherParseResult result;
    if (response.isEmpty() || response.size() > QuickSelectMatcherMaximumPayloadBytes) {
        result.error = QStringLiteral("Matcher output is empty or exceeds 512 KiB.");
        return result;
    }

    QJsonParseError parseError;
    const QJsonDocument document{QJsonDocument::fromJson(response, &parseError)};
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        result.error = QStringLiteral("Matcher output must be one JSON object.");
        return result;
    }
    const QJsonObject root{document.object()};
    if (root.value(QStringLiteral("version")).toInt(-1) != 1 || !root.value(QStringLiteral("matches")).isArray()) {
        result.error = QStringLiteral("Matcher output needs version 1 and a matches array.");
        return result;
    }

    const QJsonArray matches = root.value(QStringLiteral("matches")).toArray();
    if (matches.size() > QuickSelectMatcherMaximumMatches) {
        result.error = QStringLiteral("Matcher output exceeds 64 matches.");
        return result;
    }
    result.matches.reserve(matches.size());
    for (const QJsonValue &value : matches) {
        if (!value.isObject()) {
            result.error = QStringLiteral("Each matcher result must be an object.");
            result.matches.clear();
            return result;
        }
        const QJsonObject object{value.toObject()};
        const QJsonValue startValue{object.value(QStringLiteral("start"))};
        const QJsonValue endValue{object.value(QStringLiteral("end"))};
        if (!startValue.isDouble() || !endValue.isDouble()) {
            result.error = QStringLiteral("Each matcher result needs numeric start and end offsets.");
            result.matches.clear();
            return result;
        }
        const double startNumber{startValue.toDouble(-1)};
        const double endNumber{endValue.toDouble(-1)};
        if (startNumber < 0 || endNumber <= startNumber || endNumber > screenCodepoints || std::floor(startNumber) != startNumber
            || std::floor(endNumber) != endNumber
            || startNumber > std::numeric_limits<qsizetype>::max() || endNumber > std::numeric_limits<qsizetype>::max()) {
            result.error = QStringLiteral("Matcher offsets are outside the visible text.");
            result.matches.clear();
            return result;
        }

        QuickSelectMatcherMatch match;
        match.start = static_cast<qsizetype>(startNumber);
        match.end = static_cast<qsizetype>(endNumber);
        const QJsonValue capturesValue{object.value(QStringLiteral("captures"))};
        if (!capturesValue.isUndefined()) {
            if (!capturesValue.isObject() || capturesValue.toObject().size() > 16) {
                result.error = QStringLiteral("Captures must be an object with at most 16 entries.");
                result.matches.clear();
                return result;
            }
            const QJsonObject captures{capturesValue.toObject()};
            qsizetype captureBytes{0};
            for (auto it = captures.cbegin(); it != captures.cend(); ++it) {
                if (!quickSelectMatcherCaptureName(it.key()) || !it.value().isString()) {
                    result.error = QStringLiteral("Capture names and values are invalid.");
                    result.matches.clear();
                    return result;
                }
                const QString capture{it.value().toString()};
                captureBytes += capture.toUtf8().size();
                if (capture.contains(QChar::Null) || capture.size() > 4096 || captureBytes > 8192) {
                    result.error = QStringLiteral("Capture data exceeds its bounds.");
                    result.matches.clear();
                    return result;
                }
                match.captures.insert(it.key(), capture);
            }
        }

        const QJsonValue metadataValue{object.value(QStringLiteral("metadata"))};
        if (!metadataValue.isUndefined()) {
            if (!metadataValue.isObject()) {
                result.error = QStringLiteral("Metadata must be a JSON object.");
                result.matches.clear();
                return result;
            }
            const QJsonObject metadata{metadataValue.toObject()};
            qsizetype metadataBytes{0};
            if (metadata.size() > 32 || !quickSelectMatcherJsonValueWithinBounds(metadata, 0, metadataBytes)) {
                result.error = QStringLiteral("Metadata exceeds its depth or size limits.");
                result.matches.clear();
                return result;
            }
            match.metadata = metadata.toVariantMap();
        }
        result.matches.append(std::move(match));
    }
    result.valid = true;
    return result;
}
}
