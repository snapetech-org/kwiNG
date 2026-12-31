// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>

namespace Kwi::Elevation
{
// Never search the current directory or a shell/preset's PATH. Keep the
// original executable name: run0 is a multi-call symlink to systemd-run.
inline QString binary(const QString &provider)
{
#ifdef Q_OS_UNIX
    if (provider != QLatin1String("run0") && provider != QLatin1String("sudo") && provider != QLatin1String("doas")) return {};
    for (const auto path : {"/usr/bin/", "/bin/", "/usr/local/bin/", "/usr/sbin/", "/usr/local/sbin/", "/run/current-system/sw/bin/"}) {
        const QFileInfo file(QString::fromLatin1(path) + provider);
        if (file.isFile() && file.isExecutable() && file.ownerId() == 0) return file.absoluteFilePath();
    }
#else
    Q_UNUSED(provider)
#endif
    return {};
}
inline QStringList command(QString provider, const QString &account, const QString &file)
{
    static const QRegularExpression validAccount(QStringLiteral("\\A[A-Za-z_][A-Za-z0-9_.-]{0,63}\\z"));
    if (!validAccount.match(account).hasMatch()) return {};
    if (!file.isEmpty()) {
        if (file.size() > 4096 || !QDir::isAbsolutePath(file) || file != file.trimmed()) return {};
        for (const QChar c : file)
            if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format) return {};
        const auto sudo = binary(QStringLiteral("sudo"));
        if (sudo.isEmpty()) return {};
        return {sudo, QStringLiteral("-e"), QStringLiteral("-u"), account, QStringLiteral("--"), file};
    }
    if (provider == QLatin1String("auto")) {
        if (QDir(QStringLiteral("/run/systemd/system")).exists() && !binary(QStringLiteral("run0")).isEmpty())
            provider = QStringLiteral("run0");
        else provider = binary(QStringLiteral("sudo")).isEmpty() ? QStringLiteral("doas") : QStringLiteral("sudo");
    }
    const auto program = binary(provider);
    if (program.isEmpty()) return {};
    QStringList result{program, QStringLiteral("-u"), account};
    if (provider == QLatin1String("sudo")) result << QStringLiteral("-i");
    if (provider == QLatin1String("doas")) result << QStringLiteral("/bin/sh") << QStringLiteral("-l");
    return result;
}
}
