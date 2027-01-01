// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

namespace Kwi
{
class RemoteSystem : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantMap snapshot READ snapshot NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    explicit RemoteSystem(QObject *parent = nullptr);
    ~RemoteSystem() override;
    [[nodiscard]] bool available() const;
    [[nodiscard]] bool busy() const { return m_process.state() != QProcess::NotRunning; }
    [[nodiscard]] QVariantMap snapshot() const { return m_snapshot; }
    [[nodiscard]] QString message() const { return m_message; }
    [[nodiscard]] static QVariantMap parse(const QByteArray &bytes, bool includeProcesses);
    Q_INVOKABLE bool query(const QString &destination, bool includeProcesses, const QString &user = {}, int port = 0,
                           const QString &jumpHost = {}, const QStringList &environment = {},
                           const QString &identityFile = {}, const QString &proxyType = {},
                           const QString &proxyHost = {}, int proxyPort = 0);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clear();
Q_SIGNALS:
    void changed();
private:
    QProcess m_process;
    QTimer m_timeout;
    QByteArray m_bytes;
    QString m_destination;
    QVariantMap m_snapshot;
    QString m_message;
    bool m_aborted{}, m_includeProcesses{};
};
}
