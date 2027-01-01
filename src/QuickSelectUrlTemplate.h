// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QList>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QUrl>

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
};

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
    static const QString placeholder{QStringLiteral("{{target}}")};
    if (urlTemplate.isEmpty()) {
        return QuickSelectUrlTemplateError::Empty;
    }
    if (urlTemplate.size() > 2048) {
        return QuickSelectUrlTemplateError::TooLong;
    }
    const qsizetype placeholderIndex{urlTemplate.indexOf(placeholder)};
    if (placeholderIndex < 0) {
        return QuickSelectUrlTemplateError::MissingTarget;
    }
    if (urlTemplate.indexOf(placeholder, placeholderIndex + placeholder.size()) >= 0) {
        return QuickSelectUrlTemplateError::MultipleTargets;
    }

    QString sample{urlTemplate};
    sample.replace(placeholder, QStringLiteral("kwing-target"));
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
    if (placeholderIndex >= authorityStart && placeholderIndex < authorityEnd) {
        return QuickSelectUrlTemplateError::TargetInHost;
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
                while ((offset = argument.indexOf(QStringLiteral("{{target}}"), offset)) >= 0) {
                    ++placeholders;
                    offset += QStringLiteral("{{target}}").size();
                }
            }
            if (commandLine.isEmpty() || commandLine.size() > 2048 || command.isEmpty() || command.front().isEmpty()
                || command.front().contains(QStringLiteral("{{target}}")) || placeholders != 1 || command.size() > 65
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

inline QuickSelectCommandInvocation resolveQuickSelectCommand(const QString &program, const QStringList &arguments, const QString &target)
{
    static const QString placeholder{QStringLiteral("{{target}}")};
    if (program.isEmpty() || program.contains(QChar::Null) || arguments.size() > 64 || target.isEmpty() || target.size() > 4096
        || target.contains(QChar::Null)) {
        return {};
    }
    QuickSelectCommandInvocation invocation;
    invocation.program = program;
    qsizetype placeholders{0};
    for (const QString &argument : arguments) {
        qsizetype offset{0};
        while ((offset = argument.indexOf(placeholder, offset)) >= 0) {
            ++placeholders;
            offset += placeholder.size();
        }
        invocation.arguments.append(QString{argument}.replace(placeholder, target));
    }
    invocation.valid = placeholders == 1 && invocation.arguments.size() == arguments.size();
    return invocation.valid ? invocation : QuickSelectCommandInvocation{};
}

inline QUrl resolveQuickSelectUrlTemplate(const QString &urlTemplate, const QString &target)
{
    if (validateQuickSelectUrlTemplate(urlTemplate) != QuickSelectUrlTemplateError::None || target.isEmpty() || target.size() > 4096
        || target.contains(QChar::Null)) {
        return {};
    }

    QString resolved{urlTemplate};
    resolved.replace(QStringLiteral("{{target}}"), QString::fromLatin1(QUrl::toPercentEncoding(target)));
    const QUrl url{resolved, QUrl::StrictMode};
    return url.isValid() && !url.host().isEmpty() && (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https"))
        && url.userInfo().isEmpty()
        ? url
        : QUrl{};
}
}
