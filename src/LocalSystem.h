// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QString>
#include <QVariantMap>

namespace Kwi::LocalSystem
{
// Local read-only snapshot. Never reads command lines, environments, or other users' processes.
[[nodiscard]] QVariantMap snapshot(const QString &directory, qint64 panePid = 0, qint64 foregroundPid = 0);
}
