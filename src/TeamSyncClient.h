// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>
namespace Kwi {
class TeamSyncClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(bool writable READ writable NOTIFY changed)
    Q_PROPERTY(QVariantList packages READ packages NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString endpoint READ endpoint NOTIFY changed)
public:
    explicit TeamSyncClient(QObject *parent=nullptr);
    bool busy() const {return !m_reply.isNull();}
    bool connected() const {return m_connected;}
    bool writable() const {return m_writer;}
    QVariantList packages() const {return m_packages;}
    QString message() const {return m_message;}
    QString endpoint() const {return m_url.toDisplayString(QUrl::RemoveUserInfo);}
    static QUrl teamUrl(const QString &origin,const QString &team);
    static bool validEnvelope(const QByteArray &bytes);
    Q_INVOKABLE bool connectTeam(const QString &origin,const QString &team,const QString &token);
    Q_INVOKABLE bool refresh();
    Q_INVOKABLE bool publish(const QUrl &file,bool confirmed);
    Q_INVOKABLE bool download(const QString &id,const QUrl &destination,bool confirmed);
    Q_INVOKABLE void disconnectTeam();
Q_SIGNALS:
    void changed();
    void downloaded(const QUrl &file);
private:
    enum class Operation { List, Publish, Download };
    bool start(Operation operation,const QUrl &url,const QByteArray &bytes={});
    void finished(QNetworkReply *reply);
    bool reject(const QString &message);
    QNetworkAccessManager *m_network{}; // allocated only for an explicitly started network request
    QPointer<QNetworkReply> m_reply;
    QTimer m_poll;
    QUrl m_url,m_destination;
    QByteArray m_token,m_bytes;
    QString m_expected,m_message;
    QVariantList m_packages;
    Operation m_operation{Operation::List};
    bool m_connected{},m_writer{},m_oversized{};
};
}
