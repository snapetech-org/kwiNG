// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalAutomation.h"

#include "WindowManager.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDebug>

namespace Kwi
{
TerminalAutomation::TerminalAutomation(WindowManager &windows)
    : m_windows{windows}
{
}

void TerminalAutomation::exportOnSessionBus()
{
    auto bus = QDBusConnection::sessionBus();

    if (!bus.registerObject(QStringLiteral("/io/github/snapetech_org/kwing/Automation"), this, QDBusConnection::ExportScriptableSlots)) {
        qWarning() << "Could not register the terminal automation object:" << bus.lastError().message();
    }
}

QVariantList TerminalAutomation::ListSessions() const
{
    return m_windows.describeSessions();
}

bool TerminalAutomation::FocusSession(const QString &sessionId)
{
    return m_windows.focusSession(QUuid::fromString(sessionId));
}
}
