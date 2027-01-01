// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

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
    [[nodiscard]] Q_SCRIPTABLE QVariantMap GetCapabilities() const;
    [[nodiscard]] Q_SCRIPTABLE QVariantMap GetSessionsSnapshot() const;
    [[nodiscard]] Q_SCRIPTABLE QVariantList ListSessions() const;
    [[nodiscard]] Q_SCRIPTABLE bool FocusSession(const QString &sessionId);
    [[nodiscard]] Q_SCRIPTABLE QVariantMap FocusSessionResult(const QString &sessionId);
    [[nodiscard]] Q_SCRIPTABLE QVariantMap WorkgroupClippingAction(const QString &operation, const QString &sessionId,
                                                                   const QString &type, const QString &title,
                                                                   const QString &detail, const QString &clippingId);

Q_SIGNALS:
    Q_SCRIPTABLE void SessionsChanged(const QVariantMap &event);

private:
    WindowManager &m_windows;
    QVariantList m_lastSessions;
    quint64 m_sessionRevision{0};
};
}
