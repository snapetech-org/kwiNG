// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QList>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QUrl>

#include <algorithm>

namespace Kwi
{
enum class QuickSelectUrlTemplateError {
    None,
    Empty,
    TooLong,
    MissingTarget,
    MultipleTargets,
    InvalidUrl,
    UnsupportedScheme,
    Credentials,
    TargetInHost,
    InvalidPlaceholder,
};

inline bool isQuickSelectCaptureName(const QString &name)
{
    const auto isAsciiLetter = [](QChar character) {
        return (character >= QLatin1Char('a') && character <= QLatin1Char('z'))
            || (character >= QLatin1Char('A') && character <= QLatin1Char('Z'));
    };
    if (name.isEmpty() || name.size() > 64 || !(isAsciiLetter(name.front()) || name.front() == QLatin1Char('_'))) {
        return false;
    }
    return std::all_of(name.cbegin(), name.cend(), [isAsciiLetter](QChar character) {
        return isAsciiLetter(character) || (character >= QLatin1Char('0') && character <= QLatin1Char('9')) || character == QLatin1Char('_');
    });
}

inline QString expandQuickSelectTemplate(const QString &text,
                                         const QString &target,
                                         const QVariantMap &captures,
                                         bool percentEncode,
                                         qsizetype maximumBytes,
                                         bool *valid)
{
    if (valid) {
        *valid = false;
    }
    QString result;
    result.reserve(qMin(text.size() + target.size(), maximumBytes));
    qsizetype position{0};
    while (position < text.size()) {
        const qsizetype start{text.indexOf(QStringLiteral("{{"), position)};
        if (start < 0) {
            if (text.indexOf(QStringLiteral("}}"), position) >= 0) {
                return {};
            }
            result += text.mid(position);
            break;
        }
        result += text.mid(position, start - position);
        const qsizetype end{text.indexOf(QStringLiteral("}}"), start + 2)};
        if (end < 0) {
            return {};
        }
        const QString placeholder{text.mid(start + 2, end - start - 2)};
        QString value;
        if (placeholder == QLatin1String("target")) {
            value = target;
        } else if (placeholder.startsWith(QLatin1String("group:"))) {
            const QString name{placeholder.mid(QStringLiteral("group:").size())};
            if (!isQuickSelectCaptureName(name) || !captures.contains(name)) {
                return {};
            }
            value = captures.value(name).toString();
        } else {
            return {};
        }
        if (value.contains(QChar::Null)) {
            return {};
        }
        result += percentEncode ? QString::fromLatin1(QUrl::toPercentEncoding(value)) : value;
        if (result.toUtf8().size() > maximumBytes) {
            return {};
        }
        position = end + 2;
    }
    if (valid) {
        *valid = result.toUtf8().size() <= maximumBytes;
    }
    return result;
}

struct QuickSelectActionEntry {
    QString name;
    QString configuration;
    QString kind{QStringLiteral("url")};
    QString urlTemplate;
    QString program;
    QStringList arguments;
    QString bufferName;
};

enum class QuickSelectActionsError {
    None,
    TooLong,
    TooManyActions,
    InvalidLine,
    InvalidName,
    DuplicateName,
    InvalidTemplate,
    InvalidCommand,
    InvalidBufferName,
};

struct QuickSelectActionsParseResult {
    QList<QuickSelectActionEntry> actions;
    QString invalidTemplate;
    QuickSelectActionsError error{QuickSelectActionsError::None};
    QuickSelectUrlTemplateError templateError{QuickSelectUrlTemplateError::None};
    qsizetype line{0};
};

inline QuickSelectUrlTemplateError validateQuickSelectUrlTemplate(const QString &urlTemplate)
{
    if (urlTemplate.isEmpty()) {
        return QuickSelectUrlTemplateError::Empty;
    }
    if (urlTemplate.size() > 2048) {
        return QuickSelectUrlTemplateError::TooLong;
    }
    qsizetype targetCount{0};
    qsizetype position{0};
    QVariantMap sampleCaptures;
    while ((position = urlTemplate.indexOf(QStringLiteral("{{"), position)) >= 0) {
        const qsizetype end{urlTemplate.indexOf(QStringLiteral("}}"), position + 2)};
        if (end < 0) {
            return QuickSelectUrlTemplateError::InvalidPlaceholder;
        }
        const QString name{urlTemplate.mid(position + 2, end - position - 2)};
        if (name == QLatin1String("target")) {
            ++targetCount;
        } else if (!name.startsWith(QLatin1String("group:"))
                   || !isQuickSelectCaptureName(name.mid(QStringLiteral("group:").size()))) {
            return QuickSelectUrlTemplateError::InvalidPlaceholder;
        } else {
            sampleCaptures.insert(name.mid(QStringLiteral("group:").size()), QStringLiteral("capture-value"));
        }
        position = end + 2;
    }
    if (urlTemplate.indexOf(QStringLiteral("}}"), position) >= 0) {
        return QuickSelectUrlTemplateError::InvalidPlaceholder;
    }
    if (targetCount == 0) {
        return QuickSelectUrlTemplateError::MissingTarget;
    }
    if (targetCount > 1) {
        return QuickSelectUrlTemplateError::MultipleTargets;
    }

    QString sample;
    bool sampleValid{false};
    sample = expandQuickSelectTemplate(urlTemplate, QStringLiteral("kwing-target"), sampleCaptures, true, 8192, &sampleValid);
    if (!sampleValid) {
        return QuickSelectUrlTemplateError::InvalidUrl;
    }
    const QUrl url{sample, QUrl::StrictMode};
    if (!url.isValid() || url.host().isEmpty()) {
        return QuickSelectUrlTemplateError::InvalidUrl;
    }
    if (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")) {
        return QuickSelectUrlTemplateError::UnsupportedScheme;
    }
    const qsizetype authoritySeparator{urlTemplate.indexOf(QStringLiteral("://"))};
    if (authoritySeparator < 0) {
        return QuickSelectUrlTemplateError::InvalidUrl;
    }
    const qsizetype authorityStart{authoritySeparator + 3};
    qsizetype authorityEnd{urlTemplate.size()};
    for (const QChar delimiter : {QLatin1Char('/'), QLatin1Char('?'), QLatin1Char('#')}) {
        const qsizetype index{urlTemplate.indexOf(delimiter, authorityStart)};
        if (index >= 0) {
            authorityEnd = qMin(authorityEnd, index);
        }
    }
    const bool hasAuthorityUserInfo{urlTemplate.indexOf(QLatin1Char('@'), authorityStart) >= 0
                                    && urlTemplate.indexOf(QLatin1Char('@'), authorityStart) < authorityEnd};
    if (!url.userInfo().isEmpty() || hasAuthorityUserInfo) {
        return QuickSelectUrlTemplateError::Credentials;
    }
    for (qsizetype offset{urlTemplate.indexOf(QStringLiteral("{{"))}; offset >= 0;
         offset = urlTemplate.indexOf(QStringLiteral("{{"), offset + 2)) {
        const qsizetype end{urlTemplate.indexOf(QStringLiteral("}}"), offset + 2)};
        if (offset >= authorityStart && offset < authorityEnd) {
            return QuickSelectUrlTemplateError::TargetInHost;
        }
        if (end < 0) {
            break;
        }
    }
    return QuickSelectUrlTemplateError::None;
}

inline QuickSelectActionsParseResult parseQuickSelectActions(const QString &text)
{
    constexpr qsizetype maximumTextLength{32768};
    constexpr qsizetype maximumActions{16};
    constexpr qsizetype maximumNameLength{64};
    QuickSelectActionsParseResult result;
    if (text.size() > maximumTextLength) {
        result.error = QuickSelectActionsError::TooLong;
        return result;
    }

    QStringList names;
    const QStringList lines{text.split(QLatin1Char('\n'))};
    for (qsizetype index{0}; index < lines.size(); ++index) {
        const QString line{lines.at(index).trimmed()};
        if (line.isEmpty()) {
            continue;
        }
        if (result.actions.size() >= maximumActions) {
            result.error = QuickSelectActionsError::TooManyActions;
            result.line = index + 1;
            return result;
        }
        const qsizetype separator{line.indexOf(QStringLiteral(" = "))};
        if (separator < 0) {
            result.error = QuickSelectActionsError::InvalidLine;
            result.line = index + 1;
            return result;
        }

        const QString name{line.left(separator).trimmed()};
        const QString configuration{line.mid(separator + 3).trimmed()};
        if (name.isEmpty() || name.size() > maximumNameLength || !name.front().isLetterOrNumber()) {
            result.error = QuickSelectActionsError::InvalidName;
            result.line = index + 1;
            return result;
        }
        for (const QChar character : name) {
            if (!character.isLetterOrNumber() && character != QLatin1Char(' ') && character != QLatin1Char('_')
                && character != QLatin1Char('-')) {
                result.error = QuickSelectActionsError::InvalidName;
                result.line = index + 1;
                return result;
            }
        }
        if (names.contains(name.toCaseFolded())) {
            result.error = QuickSelectActionsError::DuplicateName;
            result.line = index + 1;
            return result;
        }

        if (configuration == QLatin1String("clipboard:primary") || configuration == QLatin1String("clipboard:standard")) {
            QuickSelectActionEntry action;
            action.name = name;
            action.configuration = configuration;
            action.kind = configuration == QLatin1String("clipboard:primary") ? QStringLiteral("primary") : QStringLiteral("clipboard");
            result.actions.append(action);
        } else if (configuration.startsWith(QStringLiteral("buffer:"))) {
            const QString bufferName{configuration.mid(QStringLiteral("buffer:").size())};
            bool validName{!bufferName.isEmpty() && bufferName.size() <= 64};
            for (const QChar character : bufferName) {
                if (!((character >= QLatin1Char('a') && character <= QLatin1Char('z'))
                      || (character >= QLatin1Char('A') && character <= QLatin1Char('Z'))
                      || (character >= QLatin1Char('0') && character <= QLatin1Char('9'))
                      || character == QLatin1Char('-') || character == QLatin1Char('_'))) {
                    validName = false;
                    break;
                }
            }
            if (!validName) {
                result.error = QuickSelectActionsError::InvalidBufferName;
                result.line = index + 1;
                return result;
            }
            QuickSelectActionEntry action;
            action.name = name;
            action.configuration = configuration;
            action.kind = QStringLiteral("buffer");
            action.bufferName = bufferName;
            result.actions.append(action);
        } else if (configuration.startsWith(QStringLiteral("command:"))) {
            const QString commandLine{configuration.mid(QStringLiteral("command:").size()).trimmed()};
            const QStringList command{QProcess::splitCommand(commandLine)};
            qsizetype placeholders{0};
            for (const QString &argument : command) {
                qsizetype offset{0};
                while ((offset = argument.indexOf(QStringLiteral("{{"), offset)) >= 0) {
                    const qsizetype end{argument.indexOf(QStringLiteral("}}"), offset + 2)};
                    if (end < 0) {
                        placeholders = -100;
                        break;
                    }
                    const QString name{argument.mid(offset + 2, end - offset - 2)};
                    if (name == QLatin1String("target")) {
                        ++placeholders;
                    } else if (!name.startsWith(QLatin1String("group:"))
                               || !isQuickSelectCaptureName(name.mid(QStringLiteral("group:").size()))) {
                        placeholders = -100;
                        break;
                    }
                    offset = end + 2;
                }
                if (argument.indexOf(QStringLiteral("}}"), offset) >= 0) {
                    placeholders = -100;
                }
            }
            if (commandLine.isEmpty() || commandLine.size() > 2048 || command.isEmpty() || command.front().isEmpty()
                || command.front().contains(QStringLiteral("{{")) || placeholders != 1 || command.size() > 65
                || commandLine.contains(QChar::Null)) {
                result.error = QuickSelectActionsError::InvalidCommand;
                result.line = index + 1;
                return result;
            }
            QuickSelectActionEntry action;
            action.name = name;
            action.configuration = configuration;
            action.kind = QStringLiteral("command");
            action.program = command.front();
            action.arguments = command.mid(1);
            result.actions.append(action);
        } else {
            const QuickSelectUrlTemplateError templateError{validateQuickSelectUrlTemplate(configuration)};
            if (templateError != QuickSelectUrlTemplateError::None) {
                result.error = QuickSelectActionsError::InvalidTemplate;
                result.templateError = templateError;
                result.invalidTemplate = configuration;
                result.line = index + 1;
                return result;
            }
            QuickSelectActionEntry action;
            action.name = name;
            action.configuration = configuration;
            action.kind = QStringLiteral("url");
            action.urlTemplate = configuration;
            result.actions.append(action);
        }
        names.append(name.toCaseFolded());
    }
    return result;
}

struct QuickSelectCommandInvocation {
    QString program;
    QStringList arguments;
    bool valid{false};
};

inline QuickSelectCommandInvocation resolveQuickSelectCommand(const QString &program,
                                                              const QStringList &arguments,
                                                              const QString &target,
                                                              const QVariantMap &captures = {})
{
    if (program.isEmpty() || program.contains(QChar::Null) || program.contains(QStringLiteral("{{")) || program.contains(QStringLiteral("}}"))
        || arguments.size() > 64 || target.isEmpty() || target.size() > 4096
        || target.contains(QChar::Null)) {
        return {};
    }
    QuickSelectCommandInvocation invocation;
    invocation.program = program;
    qsizetype placeholders{0};
    qsizetype expandedBytes{program.toUtf8().size()};
    for (const QString &argument : arguments) {
        qsizetype offset{0};
        while ((offset = argument.indexOf(QStringLiteral("{{"), offset)) >= 0) {
            const qsizetype end{argument.indexOf(QStringLiteral("}}"), offset + 2)};
            if (end < 0) {
                return {};
            }
            if (argument.mid(offset + 2, end - offset - 2) == QLatin1String("target")) {
                ++placeholders;
            }
            offset = end + 2;
        }
        bool valid{false};
        const QString expanded{expandQuickSelectTemplate(argument, target, captures, false, 8192, &valid)};
        expandedBytes += expanded.toUtf8().size();
        if (!valid || expanded.size() > 4096 || expandedBytes > 8192) {
            return {};
        }
        invocation.arguments.append(expanded);
    }
    invocation.valid = placeholders == 1 && invocation.arguments.size() == arguments.size();
    return invocation.valid ? invocation : QuickSelectCommandInvocation{};
}

inline QUrl resolveQuickSelectUrlTemplate(const QString &urlTemplate, const QString &target, const QVariantMap &captures = {})
{
    if (validateQuickSelectUrlTemplate(urlTemplate) != QuickSelectUrlTemplateError::None || target.isEmpty() || target.size() > 4096
        || target.contains(QChar::Null)) {
        return {};
    }

    bool expanded{false};
    const QString resolved{expandQuickSelectTemplate(urlTemplate, target, captures, true, 8192, &expanded)};
    if (!expanded) {
        return {};
    }
    const QUrl url{resolved, QUrl::StrictMode};
    return url.isValid() && !url.host().isEmpty() && (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https"))
        && url.userInfo().isEmpty()
        ? url
        : QUrl{};
}
}
