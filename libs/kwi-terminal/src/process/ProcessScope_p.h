// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#pragma once

#include <QDir>
#include <QString>
#include <QStringList>

class KPtyProcess;

namespace Kwi::ProcessScope
{
// Only expose launch basenames. argv and environment may contain credentials.
inline QString launchLabel(const QString &program, const QString &directory)
{
    const auto basename = [](const QString &path) {
        QString name = QDir::cleanPath(path).section(QLatin1Char('/'), -1);
        for (auto &ch : name) {
            if (!ch.isPrint()) {
                ch = QLatin1Char('_');
            }
        }
        return name.left(64);
    };
    const QString command = basename(program);
    const QString project = basename(directory);
    return project.isEmpty() ? command : command + QStringLiteral(" — ") + project;
}

void startNative(KPtyProcess &process);
[[nodiscard]] QStringList hostCommand(const QString &launcher, const QStringList &arguments, const QString &program, const QString &directory);
}
