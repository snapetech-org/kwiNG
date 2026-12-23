// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "WorkflowStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <optional>

namespace Kwi::WorkflowStore
{
namespace
{
constexpr qsizetype MaxBytes = 1024 * 1024;
constexpr qsizetype MaxEntries = 256;

QString path(Kind kind)
{
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return directory.isEmpty() ? QString{} : QDir(directory).filePath(kind == Kind::Snippets ? QStringLiteral("snippets-v1.json") : QStringLiteral("hosts-v1.json"));
}

bool validValue(Kind kind, const QString &value)
{
    return kind == Kind::Snippets ? validText(value) && !value.trimmed().isEmpty() : validDestination(value);
}

// Distinguish a missing file from a damaged file: never overwrite unreadable data.
std::optional<QJsonObject> load(Kind kind)
{
    const auto name = path(kind);
    if (name.isEmpty() || QFileInfo(name).isSymLink()) {
        return std::nullopt;
    }
    if (!QFileInfo::exists(name)) {
        return QJsonObject{};
    }
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxBytes) {
        return std::nullopt;
    }
    const auto doc = QJsonDocument::fromJson(file.read(MaxBytes + 1));
    if (!doc.isObject() || doc.object().value(QStringLiteral("version")).toInt() != 1
        || !doc.object().value(QStringLiteral("entries")).isObject()) {
        return std::nullopt;
    }
    const auto records = doc.object().value(QStringLiteral("entries")).toObject();
    if (records.size() > MaxEntries) {
        return std::nullopt;
    }
    for (auto it = records.constBegin(); it != records.constEnd(); ++it) {
        if (!validName(it.key()) || !it.value().isString() || !validValue(kind, it.value().toString())) {
            return std::nullopt;
        }
    }
    return records;
}

bool write(Kind kind, const QJsonObject &records)
{
    const auto name = path(kind);
    if (name.isEmpty() || records.size() > MaxEntries || QFileInfo(name).isSymLink()
        || !QDir().mkpath(QFileInfo(name).absolutePath())) {
        return false;
    }
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("entries"), records}}).toJson(QJsonDocument::Compact);
    if (bytes.size() > MaxBytes) {
        return false;
    }
    QSaveFile file(name);
    return file.open(QIODevice::WriteOnly)
        && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}
}

bool validText(const QString &text)
{
    if (text.size() > MaxText) {
        return false;
    }
    for (const QChar character : text) {
        const auto code = character.unicode();
        // Do not silently transform the reviewed text. Reject control characters
        // (other than ordinary editor whitespace) and bidi formatting controls.
        if ((code < 0x20 && code != '\n' && code != '\t') || (code >= 0x7f && code <= 0x9f)
            || code == 0x061c || code == 0x200e || code == 0x200f
            || (code >= 0x202a && code <= 0x202e) || (code >= 0x2066 && code <= 0x2069)) {
            return false;
        }
    }
    return true;
}

bool validName(const QString &name)
{
    return !name.isEmpty() && name.size() <= 100 && name == name.trimmed()
        && validText(name) && !name.contains(QLatin1Char('\n')) && !name.contains(QLatin1Char('\t'));
}

bool validDestination(const QString &destination)
{
    // One OpenSSH operand only. No option, URI, whitespace, password or
    // shell expansion. IPv6 literals and user@host are supported.
    static const QRegularExpression pattern(QStringLiteral("\\A(?:[a-zA-Z0-9_][a-zA-Z0-9_.-]{0,63}@)?(?:[a-zA-Z0-9_][a-zA-Z0-9_.-]*|[a-fA-F0-9:]+)\\z"));
    return destination.size() <= 255 && pattern.match(destination).hasMatch()
        && !destination.contains(QStringLiteral(":::" ));
}

QVariantList entries(Kind kind)
{
    const auto records = load(kind);
    QVariantList result;
    if (!records) {
        return result;
    }
    for (auto it = records->constBegin(); it != records->constEnd(); ++it) {
        result.append(QVariantMap{{QStringLiteral("name"), it.key()}, {QStringLiteral("value"), it.value().toString()}});
    }
    return result;
}

bool save(Kind kind, const QString &name, const QString &value)
{
    auto records = load(kind);
    if (!records || !validName(name) || !validValue(kind, value)) {
        return false;
    }
    records->insert(name, value);
    return write(kind, *records);
}

bool remove(Kind kind, const QString &name)
{
    auto records = load(kind);
    if (!records || !records->contains(name)) {
        return false;
    }
    records->remove(name);
    return write(kind, *records);
}

QStringList sshAliases()
{
    // This is an index of literal Host names, not an SSH config interpreter.
    // Never evaluate Match exec, Include, wildcard selectors or ProxyCommand.
    QFile file(QDir::home().filePath(QStringLiteral(".ssh/config")));
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxBytes) {
        return {};
    }
    QStringList aliases;
    const auto lines = QString::fromUtf8(file.read(MaxBytes + 1)).split(QLatin1Char('\n'));
    static const QRegularExpression hostLine(QStringLiteral("^\\s*Host(?:\\s+|\\s*=\\s*)([^#]+)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression whitespace(QStringLiteral("\\s+"));
    for (const auto &line : lines) {
        const auto match = hostLine.match(line);
        if (!match.hasMatch()) {
            continue;
        }
        for (auto token : match.captured(1).trimmed().split(whitespace, Qt::SkipEmptyParts)) {
            if (token.startsWith(QLatin1Char('"')) && token.endsWith(QLatin1Char('"'))) {
                token = token.mid(1, token.size() - 2);
            }
            if (validDestination(token) && !token.contains(QLatin1Char('@')) && !aliases.contains(token, Qt::CaseInsensitive)) {
                aliases.append(token);
                if (aliases.size() >= MaxEntries) {
                    return aliases;
                }
            }
        }
    }
    std::ranges::sort(aliases);
    return aliases;
}
}
