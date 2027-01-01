// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalAutomation.h"

#include "WindowManager.h"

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

TerminalAutomation::TerminalAutomation(WindowManager &windows)
    : m_windows{windows}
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
                     {QStringLiteral("perOperationGrants"), false}}},
        {QStringLiteral("cli"),
         QVariantMap{{QStringLiteral("schemaVersion"), 1},
                     {QStringLiteral("encoding"), QStringLiteral("JSON")},
                     {QStringLiteral("listSessions"), QStringLiteral("kwing --list-sessions")},
                     {QStringLiteral("watchSessions"), QStringLiteral("kwing --watch-sessions")},
                     {QStringLiteral("focusSession"), QStringLiteral("kwing --focus-session <session-id>")},
                     {QStringLiteral("addWorkgroupClipping"), QStringLiteral("kwing --add-workgroup-clipping --clipping-detail <text> [--clipping-type <type>] [--clipping-title <title>] [--target <session-id>]")},
                     {QStringLiteral("deleteWorkgroupClipping"), QStringLiteral("kwing --delete-workgroup-clipping <clipping-id> [--target <session-id>]")},
                     {QStringLiteral("reviewAddWorkgroupClipping"), QStringLiteral("kwing --workgroup-review-add-clipping --clipping-detail <text> [--clipping-type <type>] [--clipping-title <title>]")},
                     {QStringLiteral("reviewDeleteWorkgroupClipping"), QStringLiteral("kwing --workgroup-review-delete-clipping <clipping-id>")},
                     {QStringLiteral("archiveWorkgroupClippings"), QStringLiteral("kwing --archive-workgroup-clippings [--target <session-id>]")}}},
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
                     QStringLiteral("selected:bool")}},
        {QStringLiteral("operations"),
         QVariantList{operation(QStringLiteral("GetCapabilities"), {}, QStringLiteral("a{sv}; schemaVersion=1"), QStringLiteral("read-only")),
                      operation(QStringLiteral("GetSessionsSnapshot"), {}, QStringLiteral("a{sv}; versioned session snapshot"), QStringLiteral("read-only")),
                      operation(QStringLiteral("ListSessions"), {}, QStringLiteral("av of a{sv}; legacy session list"), QStringLiteral("read-only")),
                      operation(QStringLiteral("FocusSessionResult"),
                                {QStringLiteral("sessionId:string")},
                                QStringLiteral("a{sv}; FocusResult1"),
                                QStringLiteral("select pane and request window activation")),
                      operation(QStringLiteral("FocusSession"),
                                {QStringLiteral("sessionId:string")},
                                QStringLiteral("b; legacy focus result"),
                                QStringLiteral("select pane and request window activation")),
                      operation(QStringLiteral("WorkgroupClippingAction"),
                                {QStringLiteral("operation:string"), QStringLiteral("sessionId:string"), QStringLiteral("type:string"),
                                 QStringLiteral("title:string"), QStringLiteral("detail:string"), QStringLiteral("clippingId:string")},
                                QStringLiteral("a{sv}; schemaVersion=1 action result"),
                                QStringLiteral("add, delete, or archive a clipping in the active Workgroup"))}}};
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

bool TerminalAutomation::FocusSession(const QString &sessionId)
{
    return m_windows.focusSession(QUuid::fromString(sessionId));
}

QVariantMap TerminalAutomation::FocusSessionResult(const QString &sessionId)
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

QVariantMap TerminalAutomation::WorkgroupClippingAction(const QString &operation, const QString &sessionId,
                                                         const QString &type, const QString &title, const QString &detail,
                                                         const QString &clippingId)
{
    return m_windows.workgroupClippingAction(operation, sessionId, type, title, detail, clippingId);
}
}
