// SPDX-FileCopyrightText: 2027 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "QuickTerminalShortcutPortal.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDebug>
#include <QMetaType>
#include <QUuid>
#include <utility>

namespace Kwi
{
namespace
{
const QString PortalService = QStringLiteral("org.freedesktop.portal.Desktop");
const QString PortalPath = QStringLiteral("/org/freedesktop/portal/desktop");
const QString PortalInterface = QStringLiteral("org.freedesktop.portal.GlobalShortcuts");
const QString RequestInterface = QStringLiteral("org.freedesktop.portal.Request");
const QString SessionInterface = QStringLiteral("org.freedesktop.portal.Session");
const QString ShortcutId = QStringLiteral("summon-quick-terminal");

QString requestHandle(const QString &token)
{
    auto sender = QDBusConnection::sessionBus().baseService();
    if (sender.startsWith(QLatin1Char(':'))) sender.remove(0, 1);
    sender.replace(QLatin1Char(':'), QLatin1Char('_'));
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    if (sender.isEmpty()) return {};
    return QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
}

QString requestToken()
{
    return QStringLiteral("kwing_%1").arg(QUuid::createUuid().toString(QUuid::Id128));
}

PortalShortcuts shortcutsFromVariant(const QVariant &value)
{
    if (value.metaType() == QMetaType::fromType<PortalShortcuts>()) return value.value<PortalShortcuts>();
    if (value.metaType() == QMetaType::fromType<QDBusArgument>()) return qdbus_cast<PortalShortcuts>(value.value<QDBusArgument>());
    return {};
}
}

QDBusArgument &operator<<(QDBusArgument &argument, const PortalShortcut &shortcut)
{
    argument.beginStructure();
    argument << shortcut.id << shortcut.properties;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, PortalShortcut &shortcut)
{
    argument.beginStructure();
    argument >> shortcut.id >> shortcut.properties;
    argument.endStructure();
    return argument;
}

QuickTerminalShortcutPortal::QuickTerminalShortcutPortal(QString description, QObject *parent)
    : QObject(parent)
    , m_description(std::move(description))
{
    qDBusRegisterMetaType<PortalShortcut>();
    qDBusRegisterMetaType<PortalShortcuts>();

    m_requestTimeout.setSingleShot(true);
    m_requestTimeout.setInterval(120000);
    connect(&m_requestTimeout, &QTimer::timeout, this, [this] {
        clearRequest();
        m_registered = false;
        m_triggerDescription.clear();
        Q_EMIT changed();
    });

    m_serviceWatcher = new QDBusServiceWatcher(PortalService, QDBusConnection::sessionBus(),
                                                QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(m_serviceWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &newOwner) {
                if (newOwner.isEmpty()) {
                    clearRequest();
                    m_sessionHandle.clear();
                    m_version = 0;
                    m_registered = false;
                    m_triggerDescription.clear();
                    Q_EMIT changed();
                    return;
                }
                queryVersion();
                if (m_sessionHandle.isEmpty() && m_operation == Operation::None) createSession();
            });

    queryVersion();
    createSession();
}

QuickTerminalShortcutPortal::~QuickTerminalShortcutPortal()
{
    closeSession();
}

void QuickTerminalShortcutPortal::queryVersion()
{
    auto message = QDBusMessage::createMethodCall(PortalService, PortalPath,
                                                   QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    message << PortalInterface << QStringLiteral("version");
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<QDBusVariant> reply = *watcher;
        watcher->deleteLater();
        const uint version = reply.isError() ? 0 : reply.value().variant().toUInt();
        if (version != m_version) {
            m_version = version;
            Q_EMIT changed();
        }
    });
}

void QuickTerminalShortcutPortal::createSession()
{
    if (m_operation != Operation::None || !m_sessionHandle.isEmpty()) return;
    const auto token = requestToken();
    QVariantMap options{{QStringLiteral("handle_token"), token}, {QStringLiteral("session_handle_token"), token}};
    beginRequest(Operation::CreateSession, QStringLiteral("CreateSession"), {options}, token);
}

void QuickTerminalShortcutPortal::bindShortcut()
{
    if (m_sessionHandle.isEmpty() || m_operation != Operation::None) return;
    QVariantMap details{{QStringLiteral("description"), m_description}, {QStringLiteral("preferred_trigger"), QStringLiteral("F12")}};
    const PortalShortcuts shortcuts{{PortalShortcut{ShortcutId, details}}};
    QVariantMap options;
    const auto token = requestToken();
    options.insert(QStringLiteral("handle_token"), token);
    beginRequest(Operation::BindShortcuts, QStringLiteral("BindShortcuts"),
                 {QVariant::fromValue(QDBusObjectPath(m_sessionHandle)), QVariant::fromValue(shortcuts), QString{}, options}, token);
}

void QuickTerminalShortcutPortal::beginRequest(Operation operation, const QString &method,
                                                const QVariantList &arguments, const QString &token)
{
    if (token.isEmpty()) return;

    const auto path = requestHandle(token);
    if (path.isEmpty()) return;
    m_requestHandle = path;
    m_operation = operation;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.connect(PortalService, path, RequestInterface, QStringLiteral("Response"),
                     this, SLOT(onRequestResponse(uint,QVariantMap)))) {
        clearRequest();
        return;
    }
    m_requestTimeout.start();

    auto message = QDBusMessage::createMethodCall(PortalService, PortalPath, PortalInterface, method);
    message.setArguments(arguments);
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, path] {
        const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        watcher->deleteLater();
        if (path != m_requestHandle) return;
        if (reply.isError() || reply.value().path() != path) {
            clearRequest();
            Q_EMIT changed();
        }
    });
}

void QuickTerminalShortcutPortal::onRequestResponse(uint response, const QVariantMap &results)
{
    const auto operation = m_operation;
    clearRequest();
    if (response != 0) {
        m_registered = false;
        m_triggerDescription.clear();
        Q_EMIT changed();
        return;
    }

    if (operation == Operation::CreateSession) {
        const auto handle = results.value(QStringLiteral("session_handle")).toString();
        if (!handle.startsWith(QLatin1Char('/'))) {
            Q_EMIT changed();
            return;
        }
        m_sessionHandle = handle;
        const auto bus = QDBusConnection::sessionBus();
        bus.connect(PortalService, PortalPath, PortalInterface, QStringLiteral("Activated"),
                    this, SLOT(onActivated(QDBusObjectPath,QString,quint64,QVariantMap)));
        bus.connect(PortalService, PortalPath, PortalInterface, QStringLiteral("ShortcutsChanged"),
                    this, SLOT(onShortcutsChanged(QDBusObjectPath,Kwi::PortalShortcuts)));
        Q_EMIT changed();
        bindShortcut();
        return;
    }

    if (operation == Operation::BindShortcuts) {
        updateShortcuts(shortcutsFromVariant(results.value(QStringLiteral("shortcuts"))));
    }
}

void QuickTerminalShortcutPortal::onActivated(const QDBusObjectPath &sessionHandle, const QString &shortcutId,
                                               quint64 timestamp, const QVariantMap &options)
{
    Q_UNUSED(timestamp)
    Q_UNUSED(options)
    if (sessionHandle.path() == m_sessionHandle && shortcutId == ShortcutId) Q_EMIT activated();
}

void QuickTerminalShortcutPortal::onShortcutsChanged(const QDBusObjectPath &sessionHandle,
                                                      const PortalShortcuts &shortcuts)
{
    if (sessionHandle.path() == m_sessionHandle) updateShortcuts(shortcuts);
}

void QuickTerminalShortcutPortal::updateShortcuts(const PortalShortcuts &shortcuts)
{
    m_registered = false;
    m_triggerDescription.clear();
    for (const auto &shortcut : shortcuts) {
        if (shortcut.id != ShortcutId) continue;
        m_registered = true;
        m_triggerDescription = shortcut.properties.value(QStringLiteral("trigger_description")).toString();
        break;
    }
    Q_EMIT changed();
}

bool QuickTerminalShortcutPortal::configure()
{
    if (m_version < 1 || m_sessionHandle.isEmpty()) return false;
    if (m_registered && m_version >= 2) {
        auto message = QDBusMessage::createMethodCall(PortalService, PortalPath, PortalInterface, QStringLiteral("ConfigureShortcuts"));
        message << QVariant::fromValue(QDBusObjectPath(m_sessionHandle)) << QString{} << QVariantMap{};
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher] {
            const QDBusPendingReply<> reply = *watcher;
            if (reply.isError()) qWarning() << "Global shortcut portal configuration failed:" << reply.error().message();
            watcher->deleteLater();
        });
        return true;
    }

    closeSession();
    m_sessionHandle.clear();
    m_registered = false;
    m_triggerDescription.clear();
    createSession();
    Q_EMIT changed();
    return true;
}

void QuickTerminalShortcutPortal::clearRequest()
{
    m_requestTimeout.stop();
    if (!m_requestHandle.isEmpty()) {
        QDBusConnection::sessionBus().disconnect(PortalService, m_requestHandle, RequestInterface,
                                                  QStringLiteral("Response"), this,
                                                  SLOT(onRequestResponse(uint,QVariantMap)));
    }
    m_requestHandle.clear();
    m_operation = Operation::None;
}

void QuickTerminalShortcutPortal::closeSession()
{
    if (m_sessionHandle.isEmpty()) return;
    auto message = QDBusMessage::createMethodCall(PortalService, m_sessionHandle, SessionInterface, QStringLiteral("Close"));
    QDBusConnection::sessionBus().asyncCall(message);
}
}
