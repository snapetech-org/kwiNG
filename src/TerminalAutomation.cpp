// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalAutomation.h"

#include "WindowManager.h"
#include "settings/AutomationGrantStore.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDebug>
#include <algorithm>

namespace Kwi
{
namespace
{
QVariantMap operation(const QString &name, const QStringList &arguments, const QString &result, const QString &effect)
{
    return {{QStringLiteral("name"), name},
            {QStringLiteral("arguments"), arguments},
            {QStringLiteral("result"), result},
            {QStringLiteral("effect"), effect}};
}
}

TerminalAutomation::TerminalAutomation(WindowManager &windows, AutomationGrantStore &grants)
    : m_windows{windows}
    , m_grants{grants}
    , m_lastSessions{windows.describeSessions()}
{
    connect(&m_windows, &WindowManager::automationSessionsChanged, this, [this] {
        const auto sessions = m_windows.describeSessions();
        if (sessions == m_lastSessions) {
            return;
        }

        m_lastSessions = sessions;
        ++m_sessionRevision;
        Q_EMIT SessionsChanged({{QStringLiteral("schemaVersion"), 1},
                                {QStringLiteral("eventType"), QStringLiteral("sessionSnapshotChanged")},
                                {QStringLiteral("revision"), QVariant::fromValue(m_sessionRevision)},
                                {QStringLiteral("sessions"), sessions}});
    });
}

void TerminalAutomation::exportOnSessionBus()
{
    auto bus = QDBusConnection::sessionBus();

    if (!bus.registerObject(QStringLiteral("/io/github/snapetech_org/kwing/Automation"),
                            this,
                            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
        qWarning() << "Could not register the terminal automation object:" << bus.lastError().message();
    }
}

QVariantMap TerminalAutomation::GetCapabilities() const
{
    return {
        {QStringLiteral("service"), QStringLiteral("io.github.snapetech_org.kwing")},
        {QStringLiteral("interface"), QStringLiteral("io.github.snapetech_org.kwing.Automation1")},
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("transport"), QStringLiteral("D-Bus session bus")},
        {QStringLiteral("scope"), QStringLiteral("current desktop user session; private panes are omitted")},
        {QStringLiteral("authorization"),
         QVariantMap{{QStringLiteral("boundary"), QStringLiteral("session-bus clients in the current desktop user session")},
                     {QStringLiteral("perOperationGrants"), true},
                     {QStringLiteral("grantedOperations"), QStringList{QStringLiteral("focusSession")}},
                     {QStringLiteral("grantManagement"), QStringLiteral("Settings → Automation")},
                     {QStringLiteral("tokenEnvironment"), QStringLiteral("KWING_AUTOMATION_TOKEN")}}},
        {QStringLiteral("cli"),
         QVariantMap{{QStringLiteral("schemaVersion"), 1},
                     {QStringLiteral("encoding"), QStringLiteral("JSON")},
                     {QStringLiteral("capabilities"), QStringLiteral("kwing --automation-capabilities")},
                     {QStringLiteral("listSessions"), QStringLiteral("kwing --list-sessions")},
                     {QStringLiteral("watchSessions"), QStringLiteral("kwing --watch-sessions")},
                     {QStringLiteral("previewFocusSession"), QStringLiteral("kwing --preview-focus-session <session-id>")},
                     {QStringLiteral("focusSession"), QStringLiteral("kwing --focus-session <session-id> (requires KWING_AUTOMATION_TOKEN)")}}},
        {QStringLiteral("events"),
         QVariantMap{{QStringLiteral("subscriptions"), true},
                     {QStringLiteral("signal"), QStringLiteral("SessionsChanged(a{sv})")},
                     {QStringLiteral("unsubscribe"), QStringLiteral("disconnect the client signal match")}}},
        {QStringLiteral("cancellation"),
         QVariantMap{{QStringLiteral("supported"), false}, {QStringLiteral("reason"), QStringLiteral("all version 1 operations complete synchronously")}}},
        {QStringLiteral("sessionFields"),
         QStringList{QStringLiteral("sessionId:string"),
                     QStringLiteral("windowIndex:int"),
                     QStringLiteral("tabIndex:int"),
                     QStringLiteral("paneIndex:int"),
                     QStringLiteral("selected:bool"),
                     QStringLiteral("title:string"),
                     QStringLiteral("cwd:string"),
                     QStringLiteral("columns:int"),
                     QStringLiteral("rows:int")}},
        {QStringLiteral("operations"),
         QVariantList{operation(QStringLiteral("GetCapabilities"), {}, QStringLiteral("a{sv}; schemaVersion=1"), QStringLiteral("read-only")),
                      operation(QStringLiteral("GetSessionsSnapshot"), {}, QStringLiteral("a{sv}; versioned session snapshot"), QStringLiteral("read-only")),
                      operation(QStringLiteral("ListSessions"), {}, QStringLiteral("av of a{sv}; legacy session list"), QStringLiteral("read-only")),
                      operation(QStringLiteral("PreviewFocusSession"),
                                {QStringLiteral("sessionId:string")},
                                QStringLiteral("a{sv}; FocusPreview1"),
                                QStringLiteral("read-only dry run; no focus or activation requested")),
                      operation(QStringLiteral("FocusSessionResult"),
                                {QStringLiteral("sessionId:string")},
                                QStringLiteral("a{sv}; FocusResult1"),
                                QStringLiteral("legacy call; returns authorization_required without changing focus")),
                      operation(QStringLiteral("FocusSessionAuthorizedResult"),
                                {QStringLiteral("sessionId:string"), QStringLiteral("token:string")},
                                QStringLiteral("a{sv}; FocusResult1"),
                                QStringLiteral("requires a stored focusSession grant; selects pane and requests window activation")),
                      operation(QStringLiteral("FocusSession"),
                                {QStringLiteral("sessionId:string")},
                                QStringLiteral("b; legacy focus result"),
                                QStringLiteral("legacy call; returns false without changing focus"))}}};
}

QVariantMap TerminalAutomation::GetSessionsSnapshot() const
{
    return {{QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("revision"), QVariant::fromValue(m_sessionRevision)},
            {QStringLiteral("privatePanes"), QStringLiteral("omitted")},
            {QStringLiteral("sessions"), m_lastSessions}};
}

QVariantList TerminalAutomation::ListSessions() const
{
    return m_windows.describeSessions();
}

QVariantMap TerminalAutomation::PreviewFocusSession(const QString &sessionId) const
{
    const QUuid id{sessionId};
    if (id.isNull()) {
        return {{QStringLiteral("schemaVersion"), 1},
                {QStringLiteral("ok"), false},
                {QStringLiteral("code"), QStringLiteral("invalid_id")},
                {QStringLiteral("sessionId"), QString{}},
                {QStringLiteral("dryRun"), true},
                {QStringLiteral("wouldSelectPane"), false},
                {QStringLiteral("wouldRequestWindowActivation"), false}};
    }

    const auto stableId = id.toString(QUuid::WithoutBraces);
    const auto sessions = m_windows.describeSessions();
    const bool available = std::any_of(sessions.cbegin(), sessions.cend(), [&stableId](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("sessionId")).toString() == stableId;
    });
    if (!available) {
        return {{QStringLiteral("schemaVersion"), 1},
                {QStringLiteral("ok"), false},
                {QStringLiteral("code"), QStringLiteral("unavailable")},
                {QStringLiteral("sessionId"), stableId},
                {QStringLiteral("revision"), QVariant::fromValue(m_sessionRevision)},
                {QStringLiteral("dryRun"), true},
                {QStringLiteral("wouldSelectPane"), false},
                {QStringLiteral("wouldRequestWindowActivation"), false},
                {QStringLiteral("message"), QStringLiteral("Pane is unavailable, private, or no longer exists; no action was taken.")}};
    }

    return {{QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("ok"), true},
            {QStringLiteral("code"), QStringLiteral("ready")},
            {QStringLiteral("sessionId"), stableId},
            {QStringLiteral("revision"), QVariant::fromValue(m_sessionRevision)},
            {QStringLiteral("dryRun"), true},
            {QStringLiteral("wouldSelectPane"), true},
            {QStringLiteral("wouldRequestWindowActivation"), true},
            {QStringLiteral("windowActivationMayBeDeniedByCompositor"), true},
            {QStringLiteral("message"), QStringLiteral("Pane is public and available; focus would select it and request window activation. No action was taken.")}};
}

bool TerminalAutomation::FocusSession(const QString &sessionId)
{
    Q_UNUSED(sessionId);
    return false;
}

QVariantMap TerminalAutomation::FocusSessionResult(const QString &sessionId)
{
    Q_UNUSED(sessionId);
    return authorizationRequiredResult();
}

QVariantMap TerminalAutomation::FocusSessionAuthorizedResult(const QString &sessionId, const QString &token)
{
    if (!m_grants.allows(token, QStringLiteral("focusSession"))) {
        return authorizationRequiredResult();
    }
    return focusSessionResult(sessionId);
}

QVariantMap TerminalAutomation::authorizationRequiredResult() const
{
    return {{QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("ok"), false},
            {QStringLiteral("code"), QStringLiteral("authorization_required")},
            {QStringLiteral("message"), QStringLiteral("Create a focusSession grant in Settings → Automation and pass its token through KWING_AUTOMATION_TOKEN. No action was taken.")}};
}

QVariantMap TerminalAutomation::focusSessionResult(const QString &sessionId)
{
    const QUuid id{sessionId};
    if (id.isNull()) {
        return {{QStringLiteral("schemaVersion"), 1},
                {QStringLiteral("ok"), false},
                {QStringLiteral("code"), QStringLiteral("invalid_id")},
                {QStringLiteral("sessionId"), QString{}}};
    }

    const auto stableId = id.toString(QUuid::WithoutBraces);
    const auto sessions = m_windows.describeSessions();
    const bool available = std::any_of(sessions.cbegin(), sessions.cend(), [&stableId](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("sessionId")).toString() == stableId;
    });
    if (!available) {
        return {{QStringLiteral("schemaVersion"), 1},
                {QStringLiteral("ok"), false},
                {QStringLiteral("code"), QStringLiteral("unavailable")},
                {QStringLiteral("sessionId"), stableId},
                {QStringLiteral("message"), QStringLiteral("Pane is unavailable, private, or no longer exists.")}};
    }

    const bool focused = m_windows.focusSession(id);
    return {{QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("ok"), focused},
            {QStringLiteral("code"), focused ? QStringLiteral("focused") : QStringLiteral("unavailable")},
            {QStringLiteral("sessionId"), stableId},
            {QStringLiteral("paneSelected"), focused},
            {QStringLiteral("windowActivationRequested"), focused},
            {QStringLiteral("message"), focused ? QStringLiteral("Pane selected; window activation requested.")
                                                 : QStringLiteral("Pane is unavailable, private, or no longer exists.")}};
}
}
