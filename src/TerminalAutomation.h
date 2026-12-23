// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

namespace Kwi
{
class WindowManager;

class TerminalAutomation final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.snapetech_org.kwing.Automation1")

public:
    explicit TerminalAutomation(WindowManager &windows);
    void exportOnSessionBus();

public Q_SLOTS:
    [[nodiscard]] Q_SCRIPTABLE QVariantList ListSessions() const;
    [[nodiscard]] Q_SCRIPTABLE bool FocusSession(const QString &sessionId);

private:
    WindowManager &m_windows;
};
}
