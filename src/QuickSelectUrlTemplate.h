// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QString>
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
