// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "LaunchSettings.h"

#include <QByteArray>
#include <QList>
#include <QStringList>
#include <QVariantList>

#include <optional>

namespace Kwi
{
struct OpenSshConfigImport {
    QString alias;
    LaunchSettings launch;
    QStringList omittedFields;
    QString sourceRevision;
    QVariantList routeDetails;
    QStringList routeLimitations;
    QString hostKeyAlias;
    bool userKnownHostsConfigured{};
    bool globalKnownHostsConfigured{};
    int port{22};
    bool portResolved{true};
};

[[nodiscard]] std::optional<QList<OpenSshConfigImport>> parseOpenSshConfigImport(const QByteArray &bytes, const QString &sourcePath);
}
