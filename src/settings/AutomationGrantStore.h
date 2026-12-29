// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <KSharedConfig>
#include <KConfigWatcher>
#include <QObject>
#include <QVariantList>
#include <QStringList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace Kwi
{

class AutomationGrantStore final : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(AutomationGrantStore)
    QML_UNCREATABLE("Automation grants are managed by the application.")
    Q_PROPERTY(QVariantList grants READ grants NOTIFY grantsChanged)

public:
    explicit AutomationGrantStore(const QString &configFile = QStringLiteral("kwingautomationrc"), QObject *parent = nullptr);

    [[nodiscard]] QVariantList grants() const;
    [[nodiscard]] Q_INVOKABLE QVariantMap createGrant(const QString &name, const QStringList &operations);
    [[nodiscard]] Q_INVOKABLE bool revokeGrant(const QString &id);
    [[nodiscard]] bool allows(const QString &token, const QString &operation) const;

Q_SIGNALS:
    void grantsChanged();

private:
    KSharedConfigPtr m_config;
    KConfigWatcher::Ptr m_watcher;
};

}
