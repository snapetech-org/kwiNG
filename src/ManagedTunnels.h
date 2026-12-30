// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QUrl>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

namespace Kwi
{
// Window-owned OpenSSH masters. Persistent recipes contain only route and port
// settings, never credentials or shell commands. A successful mux forwarding
// request confirms setup, not reachability of the ultimate service.
class ManagedTunnels : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QVariantList recipes READ recipes NOTIFY changed)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY changed)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit ManagedTunnels(QObject *parent = nullptr);
    ~ManagedTunnels() override;
    [[nodiscard]] QVariantList entries() const;
    [[nodiscard]] QVariantList recipes() const;
    [[nodiscard]] int activeCount() const;
    [[nodiscard]] bool available() const;
    [[nodiscard]] QString error() const { return m_error; }
    static QStringList forwardArguments(const QString &type, int listenPort, const QString &target, int targetPort);
    Q_INVOKABLE bool start(const QString &type, const QString &destination, int listenPort,
                           const QString &target, int targetPort, bool reverseAccepted);
    Q_INVOKABLE bool startWithReconnect(const QString &type,const QString &destination,int listenPort,
        const QString &target,int targetPort,bool reverseAccepted,bool reconnect);
    Q_INVOKABLE bool saveRecipe(const QString &name, const QString &type, const QString &destination, int listenPort,
                                const QString &target, int targetPort, bool reconnect, const QString &revision);
    Q_INVOKABLE bool removeRecipe(const QString &name, const QString &revision);
    Q_INVOKABLE bool startRecipe(const QString &name, bool reverseAccepted);
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewOpenSshForwards(const QUrl &url, const QString &profileId) const;
    Q_INVOKABLE bool saveReviewedOpenSshForward(const QUrl &url, const QString &revision, const QString &profileId,
                                                const QString &forwardId, const QString &name);
    Q_INVOKABLE bool stop(const QString &id);
    Q_INVOKABLE bool forget(const QString &id);
Q_SIGNALS:
    void changed();
private:
    struct Entry;
    Entry *find(const QString &id) const;
    bool startWithTransport(const QString &type, const QString &destination, int listenPort, const QString &target,
                            int targetPort, bool reverseAccepted, bool reconnect, const QStringList &transportArguments);
    void startMaster(Entry *entry);
    void requestForward(Entry *entry);
    void fail(Entry *entry, const QString &message);
    void finish(Entry *entry);
    bool reject(const QString &message);
    QList<Entry *> m_entries;
    QString m_error;
};
}
