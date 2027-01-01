// SPDX-FileCopyrightText: 2027 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>

namespace Kwi
{
struct PortalShortcut {
    QString id;
    QVariantMap properties;
};

using PortalShortcuts = QList<PortalShortcut>;

QDBusArgument &operator<<(QDBusArgument &argument, const PortalShortcut &shortcut);
const QDBusArgument &operator>>(const QDBusArgument &argument, PortalShortcut &shortcut);

class QuickTerminalShortcutPortal final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool supported READ supported NOTIFY changed)
    Q_PROPERTY(QString triggerDescription READ triggerDescription NOTIFY changed)

public:
    explicit QuickTerminalShortcutPortal(QString description, QObject *parent = nullptr);
    ~QuickTerminalShortcutPortal() override;

    [[nodiscard]] bool supported() const { return m_version >= 1 && !m_sessionHandle.isEmpty(); }
    [[nodiscard]] QString triggerDescription() const { return m_triggerDescription; }
    [[nodiscard]] bool configure();

Q_SIGNALS:
    void changed();
    void activated();

private Q_SLOTS:
    void onRequestResponse(uint response, const QVariantMap &results);
    void onActivated(const QDBusObjectPath &sessionHandle, const QString &shortcutId,
                     quint64 timestamp, const QVariantMap &options);
    void onShortcutsChanged(const QDBusObjectPath &sessionHandle, const Kwi::PortalShortcuts &shortcuts);

private:
    enum class Operation { None, CreateSession, BindShortcuts };

    void queryVersion();
    void createSession();
    void bindShortcut();
    void beginRequest(Operation operation, const QString &method, const QVariantList &arguments,
                      const QString &requestToken);
    void clearRequest();
    void closeSession();
    void updateShortcuts(const PortalShortcuts &shortcuts);

    QString m_description;
    QString m_sessionHandle;
    QString m_requestHandle;
    QString m_triggerDescription;
    uint m_version{};
    Operation m_operation{Operation::None};
    bool m_registered{};
    QTimer m_requestTimeout;
    QDBusServiceWatcher *m_serviceWatcher{};
};
}

Q_DECLARE_METATYPE(Kwi::PortalShortcut)
