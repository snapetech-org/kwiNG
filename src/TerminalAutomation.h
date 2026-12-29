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
class AutomationGrantStore;

class TerminalAutomation final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.snapetech_org.kwing.Automation1")

public:
    TerminalAutomation(WindowManager &windows, AutomationGrantStore &grants);
    void exportOnSessionBus();

public Q_SLOTS:
    [[nodiscard]] Q_SCRIPTABLE QVariantMap GetCapabilities() const;
    [[nodiscard]] Q_SCRIPTABLE QVariantMap GetSessionsSnapshot() const;
    [[nodiscard]] Q_SCRIPTABLE QVariantList ListSessions() const;
    [[nodiscard]] Q_SCRIPTABLE QVariantMap PreviewFocusSession(const QString &sessionId) const;
    [[nodiscard]] Q_SCRIPTABLE bool FocusSession(const QString &sessionId);
    [[nodiscard]] Q_SCRIPTABLE QVariantMap FocusSessionResult(const QString &sessionId);
    [[nodiscard]] Q_SCRIPTABLE QVariantMap FocusSessionAuthorizedResult(const QString &sessionId, const QString &token);

Q_SIGNALS:
    Q_SCRIPTABLE void SessionsChanged(const QVariantMap &event);

private:
    WindowManager &m_windows;
    AutomationGrantStore &m_grants;
    QVariantList m_lastSessions;
    quint64 m_sessionRevision{0};

    [[nodiscard]] QVariantMap focusSessionResult(const QString &sessionId);
    [[nodiscard]] QVariantMap authorizationRequiredResult() const;
};
}
