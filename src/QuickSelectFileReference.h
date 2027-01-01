// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QRegularExpression>
#include <QString>

namespace Kwi
{
struct QuickSelectFileReference {
    QString path;
    int line{0};
    int column{0};
};

inline QuickSelectFileReference parseQuickSelectFileReference(const QString &text)
{
    static const QRegularExpression pythonLine{QStringLiteral(R"(^\s*(?:File\s+)?["'](.+)["'],\s*line\s+([1-9]\d{0,8})\s*$)")};
    static const QRegularExpression parenthesizedLine{QStringLiteral(R"(^\s*(.+)\(([1-9]\d{0,8})(?:,([0-9]\d{0,8}))?\)\s*$)")};
    static const QRegularExpression dotNetLine{QStringLiteral(R"(^\s*(.+?)\s*:\s*line\s+([1-9]\d{0,8})\s*$)")};
    static const QRegularExpression colonLine{QStringLiteral(R"(^(.+?):([1-9]\d{0,8})(?::([1-9]\d{0,8}))?$)")};

    const QString candidate{text.trimmed()};
    const auto pythonMatch{pythonLine.match(candidate)};
    const auto parenthesizedMatch{pythonMatch.hasMatch() ? QRegularExpressionMatch{} : parenthesizedLine.match(candidate)};
    const auto dotNetMatch{pythonMatch.hasMatch() || parenthesizedMatch.hasMatch() ? QRegularExpressionMatch{} : dotNetLine.match(candidate)};
    const auto colonMatch{pythonMatch.hasMatch() || parenthesizedMatch.hasMatch() || dotNetMatch.hasMatch() ? QRegularExpressionMatch{} : colonLine.match(candidate)};

    QString path{pythonMatch.hasMatch() ? pythonMatch.captured(1)
        : parenthesizedMatch.hasMatch() ? parenthesizedMatch.captured(1)
        : dotNetMatch.hasMatch() ? dotNetMatch.captured(1)
        : colonMatch.hasMatch() ? colonMatch.captured(1)
        : candidate};
    const int line{pythonMatch.hasMatch() ? pythonMatch.captured(2).toInt()
        : parenthesizedMatch.hasMatch() ? parenthesizedMatch.captured(2).toInt()
        : dotNetMatch.hasMatch() ? dotNetMatch.captured(2).toInt()
        : colonMatch.hasMatch() ? colonMatch.captured(2).toInt()
        : 0};
    const int column{parenthesizedMatch.hasMatch() ? parenthesizedMatch.captured(3).toInt()
        : colonMatch.hasMatch() ? colonMatch.captured(3).toInt()
        : 0};

    if (dotNetMatch.hasMatch()) {
        path = path.trimmed();
    }
    if (path.size() >= 2 && (path.startsWith(QLatin1Char('"')) || path.startsWith(QLatin1Char('\''))) && path.back() == path.front()) {
        path = path.mid(1, path.size() - 2);
    }

    return {path, line, column};
}
}
