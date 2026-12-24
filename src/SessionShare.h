// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>
Q_MOC_INCLUDE("TabModel.h")
namespace Kwi {
class TabModel;
class TerminalSession;
class SessionShare : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool hosting READ hosting NOTIFY changed)
    Q_PROPERTY(bool joining READ joining NOTIFY changed)
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(int port READ port NOTIFY changed)
    Q_PROPERTY(QString invitation READ invitation NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString output READ output NOTIFY changed)
    Q_PROPERTY(QString pendingDraft READ pendingDraft NOTIFY changed)
    Q_PROPERTY(bool draftsAllowed READ draftsAllowed NOTIFY changed)
public:
    explicit SessionShare(QObject *parent=nullptr);
    ~SessionShare() override;
    bool hosting() const {return m_host;}
    bool joining() const {return !m_host&&!m_socket.isNull();}
    bool connected() const {return m_authenticated;}
    int port() const {return m_server.serverPort();}
    QString invitation() const {return QString::fromLatin1(m_token);}
    QString message() const {return m_message;}
    QString output() const {return m_output;}
    QString pendingDraft() const {return m_pending;}
    bool draftsAllowed() const {return m_drafts;}
    Q_INVOKABLE bool host(TabModel *model,bool drafts,bool confirmed);
    Q_INVOKABLE bool join(int port,const QString &token,bool confirmed);
    Q_INVOKABLE bool suggest(const QString &draft);
    Q_INVOKABLE bool approve(bool accepted);
    Q_INVOKABLE void stop();
Q_SIGNALS: void changed();
private:
    bool eligible() const;
    void useSocket(QTcpSocket *socket);
    void receive();
    bool send(const QVariantMap &frame);
    void sample();
    void end(const QString &reason);
    QTcpServer m_server;
    QPointer<QTcpSocket> m_socket;
    QPointer<TabModel> m_model;
    QPointer<TerminalSession> m_session;
    QTimer m_expiry,m_tick,m_auth;
    QByteArray m_token;
    QString m_message,m_output,m_pending,m_pane;
    bool m_host{},m_authenticated{},m_drafts{};
};
}
